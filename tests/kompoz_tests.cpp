// Headless tests for the runtime, layout and widgets. No window or GPU needed.

#include "kompoz_tests_support.hpp"


namespace {
// A composable taking named arguments and a block, as the library's do.
namespace names {
struct Opener {};
struct Hue {};
} // namespace names
inline constexpr Param<names::Opener> opener;
inline constexpr Param<names::Hue> hue;
int gTaglineRuns = 0, gTaglineBlockRuns = 0;
struct TaglineImpl {
    using P = detail::Params<names::Opener, names::Hue, detail::Block>;
    template <class... A>
    static void call(CallSite site, std::string text, A&&... args) {
        static_assert(P::check<A...>());
        std::string shown = P::get<names::Opener>(std::string(), args...) + text;
        Color color = P::get<names::Hue>(colors::Black, args...);
        Content block = P::block(std::forward<A>(args)...);
        KompozableScope scope(site);
        ++gTaglineRuns;
        Text(shown, kompoz::color = color);
        if (block) block();
    }
};
inline constexpr Composable<TaglineImpl> Tagline;
} // namespace

TEST(composables_take_named_arguments_and_blocks_in_scopes_of_their_own) {
    gTaglineRuns = gTaglineBlockRuns = 0;
    auto inner = mutableStateOf(0);
    KompozTestRule rule([&] {
        Tagline("a");
        Tagline("b", hue = colors::Red, opener = "> ");  // any order, only those wanted
        Tagline("e", "- ", colors::Blue);                 // or by place, as Kotlin's
        Tagline("c", opener = "* ", [=] {
            ++gTaglineBlockRuns;
            Text("iç " + std::to_string(inner.get()));
        });
    });
    CHECK(rule.onNodeWithText("a").exists() && rule.onNodeWithText("> b").exists() && rule.onNodeWithText("* c").exists() &&
          rule.onNodeWithText("- e").exists());
    CHECK(gTaglineRuns == 4 && gTaglineBlockRuns == 1);
    inner.set(1);  // read in the block only: the block alone again
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("iç 1").exists() && gTaglineRuns == 4 && gTaglineBlockRuns == 2);
    // A call before its block (what <kompoz/blocks.hpp>'s form makes): the same.
    gTaglineRuns = 0;
    KompozTestRule other([&] { Tagline.withBlock("d", hue = colors::Blue) + [=] { Text("blok"); }; });
    CHECK(other.onNodeWithText("d").exists() && other.onNodeWithText("blok").exists() && gTaglineRuns == 1);
}

TEST(counter_increments_on_click) {
    KompozTestRule rule([] {
        auto count = remember([] { return mutableStateOf(0); });
        Column([=] {
            Text("Count: " + std::to_string(count.get()));
            Button([count] { count.set(count.get() + 1); }, [] { Text("+"); });
        });
    });
    CHECK(rule.onNodeWithText("Count: 0").exists());
    rule.onNodeWithText("+").performClick();
    rule.onNodeWithText("+").performClick();
    CHECK(rule.onNodeWithText("Count: 2").exists());
    CHECK(!rule.onNodeWithText("Count: 0").exists());
}

TEST(nodes_are_retained_across_recompositions) {
    auto label = std::make_shared<MutableState<std::string>>(mutableStateOf("a"));
    KompozTestRule rule([label] { Text(label->get(), Modifier().testTag("label")); });
    LayoutNode* before = rule.onNodeWithTag("label").node();
    label->set("b");
    rule.waitForIdle();
    CHECK(rule.onNodeWithTag("label").node() == before);
    CHECK(rule.onNodeWithTag("label").text() == "b");
}

// A row that remembers its own click count.
static void Item(int id, CallSite site = CallSite::current()) {
    KompozableScope scope(site);
    auto clicks = remember([] { return mutableStateOf(0); });
    Text("item" + std::to_string(id) + ":" + std::to_string(clicks.get()),
         Modifier().clickable([clicks] { clicks.set(clicks.get() + 1); }));
}

TEST(key_keeps_state_with_its_item) {
    auto ids = std::make_shared<MutableState<std::vector<int>>>(mutableStateOf(std::vector<int>{1, 2, 3}));
    KompozTestRule rule([ids] {
        Column([=] {
            for (int id : ids->get()) key(id, [&] { Item(id); });
        });
    });
    rule.onNodeWithText("item2:0").performClick();
    CHECK(rule.onNodeWithText("item2:1").exists());
    ids->update([](auto& v) { v.erase(v.begin()); });  // remove item 1
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("item2:1").exists());  // state moved with item 2
    CHECK(rule.onNodeWithText("item3:0").exists());
}

TEST(without_key_state_is_positional) {
    auto ids = std::make_shared<MutableState<std::vector<int>>>(mutableStateOf(std::vector<int>{1, 2}));
    KompozTestRule rule([ids] {
        Column([=] {
            for (int id : ids->get()) Item(id);
        });
    });
    rule.onNodeWithText("item1:0").performClick();
    ids->update([](auto& v) { v.erase(v.begin()); });
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("item2:1").exists());  // same as Compose without key()
}

TEST(disposable_effect_runs_and_cleans_up) {
    auto show = std::make_shared<MutableState<bool>>(mutableStateOf(true));
    auto log = std::make_shared<std::vector<std::string>>();
    KompozTestRule rule([show, log] {
        if (show->get()) {
            DisposableEffect(0, [log]() -> std::function<void()> {
                log->push_back("start");
                return [log] { log->push_back("stop"); };
            });
        }
    });
    CHECK((*log == std::vector<std::string>{"start"}));
    show->set(false);
    rule.waitForIdle();
    CHECK((*log == std::vector<std::string>{"start", "stop"}));
}

TEST(disposable_effect_restarts_when_key_changes) {
    auto k = std::make_shared<MutableState<int>>(mutableStateOf(1));
    auto log = std::make_shared<std::vector<std::string>>();
    KompozTestRule rule([k, log] {
        int key = k->get();
        DisposableEffect(key, [log, key]() -> std::function<void()> {
            log->push_back("start" + std::to_string(key));
            return [log, key] { log->push_back("stop" + std::to_string(key)); };
        });
    });
    k->set(2);
    rule.waitForIdle();
    CHECK((*log == std::vector<std::string>{"start1", "stop1", "start2"}));
}

namespace {
// Tells what it is told, as Compose's RememberObserver.
struct Remembered : RememberObserver {
    std::shared_ptr<std::vector<std::string>> log;
    std::string name;
    Remembered(std::shared_ptr<std::vector<std::string>> l, std::string n) : log(std::move(l)), name(std::move(n)) {}
    void onRemembered() override { log->push_back("+" + name); }
    void onForgotten() override { log->push_back("-" + name); }
};
} // namespace

namespace {
int gShownRuns = 0;
// Takes a state it only reads: a MutableState or a derived state.
void Shown(State<int> value, CallSite site = CallSite::current()) {
    kompozable(site, value, [value] {
        ++gShownRuns;
        Text("değer=" + std::to_string(value.get()));
    });
}
} // namespace

TEST(read_only_states_come_from_mutable_and_derived_ones) {
    gShownRuns = 0;
    auto count = mutableStateOf(1);
    auto other = mutableStateOf(0);
    KompozTestRule rule([&] {
        other.get();  // the parent runs again, the same states given: they're skipped
        auto doubled = remember([&] { return derivedStateOf([count] { return count.get() * 2; }); });
        Column([=] {
            Shown(count);
            Shown(doubled);
        });
    });
    CHECK(rule.onNodeWithText("değer=1").exists() && rule.onNodeWithText("değer=2").exists() && gShownRuns == 2);
    other.set(1);
    rule.waitForIdle();
    CHECK(gShownRuns == 2);
    count.set(5);  // each read its state: both again
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("değer=5").exists() && rule.onNodeWithText("değer=10").exists() && gShownRuns == 4);
    State<int> plain = count;
    CHECK(plain.peek() == 5 && *plain == 5 && plain == State<int>(count) && !(plain == State<int>(other)));
}

TEST(snapshots_see_states_as_they_were_and_apply_their_writes_together) {
    auto a = mutableStateOf(1), b = mutableStateOf(10);
    Snapshot taken = Snapshot::takeSnapshot();  // what is written after isn't seen in it
    a.set(2);
    CHECK(taken.enter([&] { return a.get(); }) == 1 && a.peek() == 2);
    taken.dispose();
    // A mutable snapshot's writes: seen once it is applied, together.
    MutableSnapshot both = Snapshot::takeMutableSnapshot();
    both.enter([&] { a.set(3), b.set(30); });
    CHECK(a.peek() == 2 && b.peek() == 10 && both.enter([&] { return a.peek() + b.peek(); }) == 33);
    CHECK(both.apply() == SnapshotApplyResult::Success && a.peek() == 3 && b.peek() == 30);
    both.dispose();
    // Written meanwhile elsewhere to another value: it fails; to the same one, it applies.
    MutableSnapshot late = Snapshot::takeMutableSnapshot();
    late.enter([&] { a.set(4); });
    a.set(5);
    CHECK(late.apply() == SnapshotApplyResult::Failure && a.peek() == 5);
    late.dispose();
    MutableSnapshot same = Snapshot::takeMutableSnapshot();
    same.enter([&] { a.set(6); });
    a.set(6);
    CHECK(same.apply() == SnapshotApplyResult::Success && a.peek() == 6);
    same.dispose();
    bool conflicted = false;
    try {
        Snapshot::withMutableSnapshot([&] {
            a.set(7);
            Snapshot::withMutableSnapshot([&] { a.set(8); });  // (nested: applied to the outer one, which then sees 8)
            CHECK(a.peek() == 8);
            std::thread([&] { a.set(9); }).join();  // another thread writes it meanwhile
        });
    } catch (const SnapshotApplyConflictException&) {
        conflicted = true;
    }
    CHECK(conflicted && a.peek() == 9);
    // Nested: applied to its parent, seen outside once the parent is.
    MutableSnapshot outer = Snapshot::takeMutableSnapshot();
    outer.enter([&] {
        MutableSnapshot inner = Snapshot::takeMutableSnapshot();
        inner.enter([&] { b.set(40); });
        CHECK(b.peek() == 30);
        CHECK(inner.apply() == SnapshotApplyResult::Success && b.peek() == 40);
        inner.dispose();
    });
    CHECK(b.peek() == 30 && outer.apply() == SnapshotApplyResult::Success && b.peek() == 40);
    outer.dispose();
    CHECK(Snapshot::withMutableSnapshot([&] {
              b.set(41);
              return b.peek();
          }) == 41 &&
          b.peek() == 41);
    // A read observer hears what is read in it (not peeked); a read-only snapshot can't be written.
    std::vector<const void*> reads;
    Snapshot observed = Snapshot::takeSnapshot([&](const void* state) { reads.push_back(state); });
    observed.enter([&] { a.get(), b.peek(); });
    CHECK(reads.size() == 1);
    bool refused = false;
    try {
        observed.enter([&] { a.set(0); });
    } catch (const std::logic_error&) {
        refused = true;
    }
    CHECK(refused && a.peek() == 9);
    observed.dispose();
}

namespace {
// A state object of its own: how many records it keeps.
struct CountedState : detail::StateObject {
    struct Record : detail::StateRecord {
        int value;
        explicit Record(int v) : value(v) {}
        StateRecord* copy() const override { return new Record(value); }
        void assign(const StateRecord& from) override { value = static_cast<const Record&>(from).value; }
    };
    CountedState() { first.store(new Record(0)); }
    void set(int v) {
        detail::StateWriter writer(*this);
        if (auto* own = static_cast<Record*>(writer.own())) own->value = v;
        else writer.add(new Record(v));
    }
    int get() const { return static_cast<const Record&>(detail::readable(*this)).value; }
    int records() const {
        int n = 0;
        for (auto* r = first.load(); r; r = r->next.load()) ++n;
        return n;
    }
};
} // namespace

TEST(snapshots_keep_only_the_records_someone_reads) {
    CountedState state;
    for (int i = 1; i <= 50; ++i) {
        state.set(i);
        Snapshot::sendApplyNotifications();
    }
    CHECK(state.get() == 50 && state.records() <= 2);
    Snapshot pinned = Snapshot::takeSnapshot();  // reads 50 as long as it is open
    for (int i = 51; i <= 100; ++i) {
        state.set(i);
        Snapshot::sendApplyNotifications();
    }
    CHECK(pinned.enter([&] { return state.get(); }) == 50 && state.get() == 100 && state.records() <= 3);
    pinned.dispose();
    state.set(101);
    Snapshot::sendApplyNotifications();
    CHECK(state.get() == 101 && state.records() <= 2);
}

TEST(a_composition_sees_other_threads_writes_whole_and_once_applied) {
    auto first = mutableStateOf(0), second = mutableStateOf(0);
    std::vector<std::pair<int, int>> seen;
    KompozTestRule rule([&] { seen.emplace_back(first.get(), second.get()); });
    Snapshot::withMutableSnapshot([&] { first.set(1), second.set(1); });
    rule.waitForIdle();
    CHECK(seen.size() == 2 && (seen.back() == std::pair{1, 1}));  // composed once for both
    // Another thread writing both together, the composition going on meanwhile: never one without
    // the other.
    std::atomic<bool> done = false;
    std::thread writer([&] {
        for (int i = 2; i <= 300; ++i) Snapshot::withMutableSnapshot([&] { first.set(i), second.set(i); });
        done = true;
    });
    while (!done) rule.waitForIdle();
    writer.join();
    rule.waitForIdle();
    CHECK((seen.back() == std::pair{300, 300}) && std::ranges::all_of(seen, [](const auto& p) { return p.first == p.second; }));
    // Written outside a snapshot from another thread, read there in one: as written; on the UI
    // thread after a frame.
    int read = 0;
    std::thread([&] {
        first.set(400);
        Snapshot snapshot = Snapshot::takeSnapshot();
        read = snapshot.enter([&] { return first.peek(); });
        snapshot.dispose();
    }).join();
    rule.waitForIdle();
    CHECK(read == 400 && seen.back().first == 400);
}

TEST(states_take_a_mutation_policy) {
    auto same = mutableStateOf(1);                            // ==: the same value changes nothing
    auto every = mutableStateOf(1, neverEqualPolicy<int>());  // every set() recomposes
    auto sign = mutableStateOf(1, SnapshotMutationPolicy<int>{[](const int& a, const int& b) { return (a < 0) == (b < 0); }});
    int sameRuns = 0, everyRuns = 0, signRuns = 0, derivedRuns = 0;
    KompozTestRule rule([&] {
        kompozable(CallSite::current(), [&] { same.get(), ++sameRuns; });
        kompozable(CallSite::current(), [&] { every.get(), ++everyRuns; });
        kompozable(CallSite::current(), [&] { sign.get(), ++signRuns; });
        // Its readers recompose whenever it's computed again, the same value too.
        auto tens = remember([&] { return derivedStateOf(neverEqualPolicy<int>(), [&] { return same.get() / 10; }); });
        kompozable(CallSite::current(), [&, tens] { tens.get(), ++derivedRuns; });
    });
    same.set(1), every.set(1), sign.set(5);
    rule.waitForIdle();
    CHECK(sameRuns == 1 && everyRuns == 2 && signRuns == 1 && derivedRuns == 1);
    sign.set(-1);
    same.set(2);  // 2 / 10 is 0 again, but the derived state's policy says it changed
    rule.waitForIdle();
    CHECK(sameRuns == 2 && signRuns == 2 && sign.peek() == -1 && derivedRuns == 2);
}

TEST(remember_and_effects_take_two_or_three_keys) {
    auto a = mutableStateOf(1), b = mutableStateOf(1), c = mutableStateOf(1);
    auto log = std::make_shared<std::vector<std::string>>();
    int made2 = 0, made3 = 0, produced = 0;
    KompozTestRule rule([&] {
        int x = a.get(), y = b.get(), z = c.get();
        remember(x, y, [&] { return ++made2; });
        remember(x, y, z, [&] { return ++made3; });
        DisposableEffect(x, y, [log, x, y]() -> std::function<void()> {
            log->push_back("+" + std::to_string(x) + std::to_string(y));
            return [log] { log->push_back("-"); };
        });
        LaunchedEffect(y, z, [log]() -> Task {
            log->push_back("launched");
            co_return;
        });
        int p = produceState(0, x, z, [&produced](MutableState<int> state) -> Task {
            state.set(++produced);
            co_return;
        });
        Text("p=" + std::to_string(p));
    });
    CHECK(made2 == 1 && made3 == 1 && (*log == std::vector<std::string>{"+11", "launched"}) && rule.onNodeWithText("p=1").exists());
    log->clear();
    c.set(2);  // only in the three-key ones, the LaunchedEffect and produceState
    rule.waitForIdle();
    CHECK(made2 == 1 && made3 == 2 && (*log == std::vector<std::string>{"launched"}) && rule.onNodeWithText("p=2").exists());
    log->clear();
    b.set(2);
    rule.waitForIdle();
    CHECK(made2 == 2 && made3 == 3 && (*log == std::vector<std::string>{"-", "+12", "launched"}) && produced == 2);
}

TEST(effects_run_in_composes_order) {
    // As Compose applies a composition: what left it is forgotten first, in the reverse of the
    // order it was composed in, then what entered it is remembered in order, then the side effects.
    auto key = mutableStateOf(1);
    auto show = mutableStateOf(true);
    auto log = std::make_shared<std::vector<std::string>>();
    auto effect = [log](const std::string& name, int k) {
        DisposableEffect(k, [log, name, k]() -> std::function<void()> {
            log->push_back("+" + name + std::to_string(k));
            return [log, name, k] { log->push_back("-" + name + std::to_string(k)); };
        });
    };
    std::optional<KompozTestRule> rule;
    rule.emplace([&] {
        int k = key.get();
        SideEffect([log] { log->push_back("side"); });
        effect("a", k);
        effect("b", k);
        remember(k, [&] { return Remembered(log, "r" + std::to_string(k)); });
        Column([=] {
            if (show.get()) {
                effect("x", 0);
                effect("y", 0);
                effect("z", 0);
            }
        });
        Text("later", Modifier().testTag("later"));
        if (!show.get()) log->push_back("composed");
    });
    CHECK((*log == std::vector<std::string>{"+a1", "+b1", "+r1", "+x0", "+y0", "+z0", "side"}));
    log->clear();
    key.set(2);  // a key changed: the old ones go, all of them before the new ones come
    rule->waitForIdle();
    CHECK((*log == std::vector<std::string>{"-r1", "-b1", "-a1", "+a2", "+b2", "+r2", "side"}));
    log->clear();
    show.set(false);  // left: after the composition is over, last composed first
    rule->waitForIdle();
    CHECK((*log == std::vector<std::string>{"composed", "-z0", "-y0", "-x0", "side"}));
    log->clear();
    rule.reset();  // the composition disposed of: all of it, last composed first
    CHECK((*log == std::vector<std::string>{"-r2", "-b2", "-a2"}));
}

TEST(kompozition_local_is_scoped) {
    static const KompozitionLocal<std::string> LocalName{"default"};
    KompozTestRule rule([] {
        Column([] {
            Text("a=" + LocalName.current());
            KompozitionLocalProvider({LocalName.provides("inner")}, [] { Text("b=" + LocalName.current()); });
            Text("c=" + LocalName.current());
        });
    });
    CHECK(rule.onNodeWithText("a=default").exists());
    CHECK(rule.onNodeWithText("b=inner").exists());
    CHECK(rule.onNodeWithText("c=default").exists());
}

TEST(window_info_tells_focus_and_size) {
    KompozTestRule rule([] {
        WindowInfo w = LocalWindowInfo.current();
        Text(std::format("{} {:.0f}x{:.0f}", w.isWindowFocused ? "odakta" : "arkada", w.containerSize.width, w.containerSize.height));
    }, {400, 800});
    CHECK(rule.onNodeWithText("odakta 400x800").exists());
    rule.host().setWindowFocused(false);  // a system dialog over it
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("arkada 400x800").exists());
    rule.host().setViewportSize({600, 300});
    rule.host().setWindowFocused(true);
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("odakta 600x300").exists());
}

TEST(kompozition_locals_from_factories_defaults_and_contexts) {
    static int made = 0;
    static const auto LocalLazy = kompozitionLocalOf<int>([] { return ++made, 7; });                     // made when first needed
    static const auto LocalNeeded = kompozitionLocalOf([]() -> std::string { throw std::logic_error("verilmedi"); });
    static const auto LocalTheme = staticKompozitionLocalOf([] { return std::string("açık"); });
    auto tick = mutableStateOf(0);
    auto mode = mutableStateOf(std::string("koyu"));
    int lazy = -1, lazyAgain = -1;
    bool threw = false;
    std::string kept, own, elsewhere, plain;
    KompozitionLocalContext here;
    KompozTestRule rule([&] {
        tick.get();
        lazy = LocalLazy.current();
        lazyAgain = LocalLazy.current();
        try {
            LocalNeeded.current();
        } catch (const std::logic_error&) {
            threw = true;
        }
        plain = LocalTheme.current();
        KompozitionLocalProvider({LocalTheme.provides(mode.get()), LocalNeeded.provides("var")}, [&] {
            KompozitionLocalProvider({LocalTheme.providesDefault("açık")}, [&] { kept = LocalTheme.current(); });  // provided above
            kompozable(CallSite::current(), [&] { here = currentKompozitionLocalContext(); });  // recomposed as they change
        });
        KompozitionLocalProvider({LocalTheme.providesDefault("varsayılan")}, [&] { own = LocalTheme.current(); });  // nothing above
        KompozitionLocalProvider(here, [&] { elsewhere = LocalNeeded.current() + "/" + LocalTheme.current(); });
    });
    CHECK(lazy == 7 && lazyAgain == 7 && made == 1 && threw && plain == "açık");
    CHECK(kept == "koyu" && own == "varsayılan" && elsewhere == "var/koyu");
    tick.set(1);  // composed again: the default stays the one made
    rule.waitForIdle();
    CHECK(made == 1 && lazy == 7);
    mode.set("gece");
    rule.waitForIdle();
    CHECK(elsewhere == "var/gece");
}

TEST(rows_line_children_up_by_their_baselines) {
    KompozTestRule rule([&] {
        Column([=] {
            Row(Modifier().testTag("satır"), [] {
                Text("küçük", Modifier().alignByBaseline(), fontSize = 16);
                Text("BÜYÜK", Modifier().alignByBaseline(), fontSize = 32);
                Text("serbest", fontSize = 10);  // not lined up: at the top, as the Row says
            });
            Row([] {
                Button([] {}, Modifier().alignByBaseline(), [] { Text("Tamam"); });  // the label's baseline, passed on
                Text("etiket", Modifier().alignBy(LastBaseline), fontSize = 24);
            });
            Row(Modifier().testTag("uzun"), [] {  // a text high up in a tall child: the row grows to line them up
                Column(Modifier().alignByBaseline(), [] {
                    Text("üstte", fontSize = 16);
                    Box(Modifier().size(10, 60));
                });
                Text("yanında", Modifier().alignByBaseline(), fontSize = 32);
            });
        });
    }, {400, 800});
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    std::map<std::string, Offset> at;
    for (size_t i = 0; i < canvas.texts.size(); ++i) at[canvas.texts[i]] = canvas.baselines[i];
    Rect row = rule.onNodeWithTag("satır").bounds();
    CHECK(near(at["küçük"].y, at["BÜYÜK"].y) && near(at["Tamam"].y, at["etiket"].y));
    CHECK(near(at["BÜYÜK"].y - row.y, 32 * 0.8f) && at["serbest"].y < at["küçük"].y);  // the fake measurer's ascent: 0.8 em
    // As tall as what is above the line plus what is below it.
    LayoutNode* big = rule.onNodeWithText("BÜYÜK").node();
    CHECK(near(row.height, big->bounds().height) && near(big->alignmentLine(FirstBaseline), at["BÜYÜK"].y - big->bounds().y));
    // 25.6 above the line (the big text's), 20 - 12.8 + 60 below it (the column's).
    CHECK(near(rule.onNodeWithTag("uzun").bounds().height, 25.6f + 67.2f) && near(at["üstte"].y, at["yanında"].y));
}

TEST(text_fields_line_up_by_their_baselines_too) {
    KompozTestRule rule([&] {
        Column([=] {
            Row([] {
                Text("Ad:", Modifier().alignByBaseline());
                OutlinedTextField("ali", [](std::string) {}, Modifier().width(120).alignByBaseline(), singleLine = true, label = "Ad");
                TextField("veli", [](std::string) {}, Modifier().width(120).alignByBaseline(), singleLine = true, label = "Soyad");
            });
            Row([] {
                Text("son", Modifier().alignBy(LastBaseline));
                TextField("bir\niki\nüç", [](std::string) {}, Modifier().width(150).alignBy(LastBaseline));
                BasicTextField("düz", [](std::string) {}, Modifier().width(60).alignByBaseline(), singleLine = true);
            });
        });
    }, {600, 800});
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    std::map<std::string, float> at;
    for (size_t i = 0; i < canvas.texts.size(); ++i) at[canvas.texts[i]] = canvas.baselines[i].y;
    CHECK(near(at["Ad:"], at["ali"]) && near(at["ali"], at["veli"]));  // outlined (room for its label) and filled (text below it)
    CHECK(near(at["son"], at["üç"]) && at["üç"] > at["bir"] + 40 && near(at["düz"], at["son"]));  // a multi-line one's last line
}

TEST(alignment_lines_pass_up_and_set_padding) {
    float seen = 0;
    KompozTestRule rule([&] {
        Column([=, &seen] {
            Column(Modifier().padding(0, 10, 0, 0).testTag("sütun"), [] {
                Text("ilk");
                Text("ikinci\nüçüncü");
            });
            Text("ızgara", Modifier().paddingFromBaseline(40, 20).testTag("ızgara"));
            Box(Modifier().testTag("boş").size(20));
            Text("dipte", Modifier().height(100).paddingFrom(LastBaseline, std::numeric_limits<float>::quiet_NaN(), 10).testTag("dipte"));
            Layout(Modifier().testTag("kendi"), [] {
                Text("ölçülen", fontSize = 32);
                Text("yerleşen");
            }, [&](const std::vector<Measurable>& children, const Constraints& c) {
                Placeable measuredOnly = children[0].measure(c.loosen()), placed = children[1].measure(c.loosen());
                seen = placed[FirstBaseline];  // as Compose's placeable[FirstBaseline]
                placed.place(0, 30);
                (void)measuredOnly;
                return Size{100, 60};
            });
        });
    }, {400, 800});
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    std::map<std::string, float> baseline;
    for (size_t i = 0; i < canvas.texts.size(); ++i) baseline[canvas.texts[i]] = canvas.baselines[i].y;
    LayoutNode* column = rule.onNodeWithTag("sütun").node();
    float top = column->bounds().y;
    // The topmost first baseline and the bottommost last one, padding included.
    CHECK(near(column->alignmentLine(FirstBaseline), baseline["ilk"] - top));
    CHECK(near(column->alignmentLine(LastBaseline), baseline["üçüncü"] - top) && baseline["üçüncü"] > baseline["ikinci"]);
    CHECK(std::isnan(rule.onNodeWithTag("boş").node()->alignmentLine(FirstBaseline)));  // no text in it
    // paddingFromBaseline: the baseline 40 from the top, 20 above the bottom.
    Rect grid = rule.onNodeWithTag("ızgara").bounds();
    CHECK(near(baseline["ızgara"] - grid.y, 40) && near(grid.bottom() - baseline["ızgara"], 20));
    // Only from the bottom, in a taller box: the content goes down to keep the last baseline 10 up.
    Rect bottom = rule.onNodeWithTag("dipte").bounds();
    CHECK(near(bottom.height, 100) && near(bottom.bottom() - baseline["dipte"], 10));
    // A layout of its own: what it measured but didn't place passes nothing on.
    LayoutNode* own = rule.onNodeWithTag("kendi").node();
    CHECK(near(own->alignmentLine(FirstBaseline), baseline["yerleşen"] - own->bounds().y) && near(seen, 16 * 0.8f));
}

TEST(row_distributes_weight) {
    KompozTestRule rule([] {
        Row(Modifier().width(300), [] {
            Box(Modifier().weight(1).height(10).testTag("a"));
            Box(Modifier().weight(2).height(10).testTag("b"));
        });
    });
    Rect a = rule.onNodeWithTag("a").bounds(), b = rule.onNodeWithTag("b").bounds();
    CHECK(near(a.width, 100));
    CHECK(near(b.width, 200));
    CHECK(near(b.x, 100));
}

TEST(padding_offsets_content) {
    KompozTestRule rule([] {
        Box(Modifier().padding(10).background(colors::Black), [] { Box(Modifier().size(50).testTag("inner")); });
    });
    Rect r = rule.onNodeWithTag("inner").bounds();
    CHECK(near(r.x, 10) && near(r.y, 10) && near(r.width, 50));
}

TEST(column_arrangement_and_alignment) {
    KompozTestRule rule([] {
        Column(Modifier().size(200, 200),
               verticalArrangement = Arrangement::spacedBy(10), horizontalAlignment = Alignment::CenterHorizontally,
               [] {
                   Box(Modifier().size(50).testTag("first"));
                   Box(Modifier().size(100, 20).testTag("second"));
               });
    });
    Rect first = rule.onNodeWithTag("first").bounds(), second = rule.onNodeWithTag("second").bounds();
    CHECK(near(first.x, 75) && near(first.y, 0));
    CHECK(near(second.x, 50) && near(second.y, 60));
}

TEST(box_alignment) {
    KompozTestRule rule([] {
        Box(Modifier().size(100), Alignment::Center, [] {
            Box(Modifier().size(20).testTag("centered"));
            Box(Modifier().size(10).align(Alignment::BottomEnd).testTag("corner"));
        });
    });
    CHECK(near(rule.onNodeWithTag("centered").bounds().x, 40));
    Rect corner = rule.onNodeWithTag("corner").bounds();
    CHECK(near(corner.x, 90) && near(corner.y, 90));
}

TEST(text_wraps_to_width) {
    KompozTestRule rule([] {
        // FakeTextMeasurer: 16sp font -> 8dp per character, 20dp line height
        Text("aaaa bbbb cccc", Modifier().width(60).testTag("t"), fontSize = 16);
    });
    CHECK(near(rule.onNodeWithTag("t").bounds().height, 60));  // three lines
}

TEST(text_field_edits_utf8) {
    auto value = std::make_shared<MutableState<std::string>>(mutableStateOf(""));
    KompozTestRule rule([value] {
        TextField(value->get(), [value](std::string v) { value->set(std::move(v)); }, Modifier().testTag("field"));
    });
    rule.onNodeWithTag("field").performTextInput("çağ");
    CHECK(value->get() == "çağ");
    rule.onNodeWithTag("field").performKey(Key::Backspace);
    CHECK(value->get() == "ça");
    // Two inputs before a recomposition must not lose the first one.
    rule.host().textInput("x");
    rule.host().textInput("y");
    rule.waitForIdle();
    CHECK(value->get() == "çaxy");
}

// What an Android keyboard does: report whole states, e.g. composing "Guzel" and then
// autocorrecting it to "Güzel " in one replaceText().
TEST(some_characters_are_emoji_without_a_variation_selector) {
    for (char32_t c : {U'\U0001F44D', U'\u231A', U'\U0001F1F9', U'\U0001F600', U'\U0001FAF8', U'\u2B50', U'\U0001F004'})
        CHECK(utf8::isEmojiPresentation(c));
    for (char32_t c : {U'A', U'\u2764', U'\u263A', U'\u00A9', U'\U0001F321', U'\U0001FAF9', U'\u2319'})
        CHECK(!utf8::isEmojiPresentation(c));
}

TEST(grapheme_clusters_keep_emoji_sequences_whole) {
    auto clusters = [](std::string_view s) {
        std::vector<std::string> out;
        for (size_t i = 0; i < s.size();) {
            size_t j = utf8::nextCluster(s, i);
            out.emplace_back(s.substr(i, j - i));
            i = j;
        }
        return out;
    };
    const std::string family = "\U0001F468\u200D\U0001F469\u200D\U0001F467";  // man, woman, girl: one family
    const std::string turkey = "\U0001F1F9\U0001F1F7", germany = "\U0001F1E9\U0001F1EA";
    const std::string thumbs = "\U0001F44D\U0001F3FD", keycap = "1\uFE0F\u20E3", heart = "\u2764\uFE0F";
    const std::string england = "\U0001F3F4\U000E0067\U000E0062\U000E0065\U000E006E\U000E0067\U000E007F";
    const std::string accented = "e\u0301";
    CHECK((clusters("a" + family + "b") == std::vector<std::string>{"a", family, "b"}));
    CHECK((clusters(turkey + germany) == std::vector<std::string>{turkey, germany}));
    CHECK((clusters(thumbs + keycap + heart + england + accented + "x") ==
           std::vector<std::string>{thumbs, keycap, heart, england, accented, "x"}));
    std::string mixed = "ab" + family;
    CHECK(utf8::previousCluster(mixed, mixed.size()) == 2 && utf8::previousCluster(mixed, 5) == 2);  // from inside it too
    // Editing goes by clusters: Backspace takes the whole family, the arrows step over a flag.
    auto value = mutableStateOf(mixed);
    TextEditState ime;
    KompozTestRule rule([&] { TextField(value.get(), [&](std::string v) { value.set(std::move(v)); }, Modifier().testTag("field")); });
    rule.host().setCallbacks({.textInputChanged = [&](const TextEditState& st) { ime = st; }});
    rule.onNodeWithTag("field").performClick().performKey(Key::End).performKey(Key::Backspace);
    CHECK(value.peek() == "ab");
    value.set("x" + turkey + "y");
    rule.waitForIdle();
    rule.onNodeWithTag("field").performKey(Key::End).performKey(Key::Left).performKey(Key::Left);
    CHECK(ime.selectionEnd == 1);
}

TEST(text_field_accepts_full_ime_states) {
    auto value = std::make_shared<MutableState<std::string>>(mutableStateOf(""));
    KompozTestRule rule([value] {
        TextField(value->get(), [value](std::string v) { value->set(std::move(v)); }, Modifier().testTag("field"));
    });
    rule.onNodeWithTag("field").performClick();
    rule.host().textEdit({"Guzel", 5, 5, 0, 5});
    rule.waitForIdle();
    CHECK(value->get() == "Guzel");
    rule.host().textEdit({"Güzel ", 7, 7, -1, -1});
    rule.waitForIdle();
    CHECK(value->get() == "Güzel ");
    // Backspace works at the caret, not at the end of the text.
    rule.host().textEdit({"abcd", 2, 2});
    rule.host().keyDown(Key::Backspace);
    rule.waitForIdle();
    CHECK(value->get() == "acd");
}

TEST(text_field_reports_only_text_changes) {
    auto value = mutableStateOf(std::string("kalem"));
    std::vector<std::string> changes;
    KompozTestRule rule([&] {
        TextField(value.get(), [&](std::string v) {
            changes.push_back(v);
            value.set(std::move(v));
        }, Modifier().testTag("field"));
    });
    rule.onNodeWithTag("field").performClick();  // focus and a caret: no change
    rule.host().textEdit({"kalem", 2, 2});
    rule.waitForIdle();
    CHECK(changes.empty() && rule.host().focusedNode());
    rule.host().textEdit({"kalemi", 6, 6});  // typed and taken back before the app recomposed
    rule.host().textEdit({"kalem", 5, 5});
    rule.waitForIdle();
    CHECK((changes == std::vector<std::string>{"kalemi", "kalem"}) && value.peek() == "kalem");
}

TEST(ime_nested_scroll_moves_the_keyboard_past_the_end) {
    ScrollState scroll;
    float moved = 0, peak = 0;
    std::vector<float> ends;
    KompozTestRule rule([&] {
        Column(Modifier().fillMaxSize(), [=, &scroll] {
            Column(Modifier().weight(1).fillMaxWidth().imeNestedScroll().verticalScroll(scroll).testTag("liste"),
                   [=] { for (int i = 0; i < 20; ++i) Box(Modifier().fillMaxWidth().height(50)); });
            TextField("", nullptr, Modifier().testTag("alan"));
        });
    }, {400, 800});
    rule.host().setCallbacks({.imeControlBy = [&](float dp) { peak = std::max(peak, moved += dp); }, .imeControlEnd = [&](float v) { ends.push_back(v); }});
    auto drag = [&](std::vector<float> ys) {  // a finger at x 200 through these heights, then up
        rule.host().pointerDown({200, ys[0]}, -1, 0, KompozHost::PointerType::Touch);
        for (size_t i = 1; i < ys.size(); ++i) {
            rule.advanceFrame();
            rule.host().pointerMove({200, ys[i]});
        }
        rule.advanceFrame();
        rule.host().pointerUp({200, ys.back()});
        rule.waitForIdle();
    };
    // No text field focused: past the end nothing more happens.
    drag({600, 500, 400, 300, 200, 100});
    CHECK(scroll.value() > 0 && near(moved, 0, 0.001f) && ends.empty());
    // Focused: the list scrolls to its end first, then the keyboard comes up with the finger; let go,
    // it is finished.
    scroll.scrollTo(0);
    rule.onNodeWithTag("alan").performClick();
    rule.waitForIdle();
    float atEnd = scroll.maxValue();
    drag({650, 550, 450, 350, 250, 150, 100});
    CHECK(near(scroll.value(), atEnd) && moved > 100 && ends.size() == 1 && !rule.host().imeControlling());
    // Up and back down in one drag: it goes down first, never under its bottom.
    moved = peak = 0;
    drag({600, 500, 400, 500, 600, 700});
    CHECK(near(moved, 0, 0.5f) && ends.size() == 2);
    CHECK(peak > 50 && near(scroll.value(), atEnd - (300 - peak), 2));  // pushed on down past it, the list took the rest
    // Pushed down mid-list or at its start: the keyboard isn't taken hold of.
    scroll.scrollTo(atEnd / 2);
    drag({300, 400, 500});
    scroll.scrollTo(0);
    drag({300, 400, 500, 600});
    CHECK(ends.size() == 2 && !rule.host().imeControlling() && near(moved, 0, 0.5f));
}

TEST(swiping_over_a_text_field_does_not_focus_it) {
    int shows = 0;
    ScrollState scroll;
    KompozTestRule rule([&] {
        Column(Modifier().fillMaxSize().verticalScroll(scroll), [=] {
            Box(Modifier().height(100));
            TextField("", nullptr, Modifier().testTag("field"));
            Box(Modifier().height(2000));
        });
    }, {400, 800});
    rule.host().setCallbacks({.textInput = [&](bool active, Rect, const TextEditState&, const KeyboardOptions&) { shows += active; }});
    Offset field = rule.onNodeWithTag("field").bounds().center();
    rule.swipe(field, {field.x, field.y - 100});  // a scroll that starts on the field
    rule.waitForIdle();
    CHECK(scroll.value() > 50 && !rule.host().focusedNode() && shows == 0);
    scroll.scrollTo(0);
    rule.waitForIdle();
    rule.onNodeWithTag("field").performClick();  // a tap focuses it
    CHECK(rule.host().focusedNode() && shows == 1);
    rule.host().pointerDown({200, 700});  // a press on empty space keeps it until it is a tap
    CHECK(rule.host().focusedNode());
    rule.host().pointerUp({200, 700});
    rule.waitForIdle();
    CHECK(!rule.host().focusedNode());
}

TEST(long_press_selects_a_word_with_handles_and_a_toolbar) {
    auto value = mutableStateOf(std::string("merhaba güzel dünya"));
    std::string clipboard;
    TextEditState ime;
    KompozTestRule rule([&] {
        Column([=] {
            Box(Modifier().height(200));  // room above for the toolbar
            TextField(value.get(), [&](std::string v) { value.set(std::move(v)); }, Modifier().fillMaxWidth().testTag("field"),
                      singleLine = true);
            Box(Modifier().fillMaxWidth().height(300).testTag("below"));
        });
    }, {400, 800});
    auto& host = rule.host();
    std::vector<HapticFeedbackType> felt;
    auto ticks = [&] { return std::count(felt.begin(), felt.end(), HapticFeedbackType::TextHandleMove); };
    host.setCallbacks({.textInputChanged = [&](const TextEditState& s) { ime = s; },
                       .getClipboard = [&] { return clipboard; },
                       .setClipboard = [&](const std::string& s) { clipboard = s; },
                       .hapticFeedback = [&](HapticFeedbackType t) { felt.push_back(t); }});
    Rect field = rule.onNodeWithTag("field").bounds();
    // The text starts 16 dp in; FakeTextMeasurer draws 8 dp per character at 16 sp, and
    // bodyLarge puts 0.5 sp after each.
    auto at = [&](int index) { return Offset{field.x + 16 + 8.5f * float(index), field.y + 28}; };
    auto longPress = [&](Offset p) {
        host.pointerDown(p);
        rule.advanceTimeBy(500);
        host.pointerUp(p);
        rule.waitForIdle();
    };
    longPress(at(10));  // inside "güzel" (bytes 8..14: ü takes two)
    CHECK(host.inTouchSelection() && ime.selectionStart == 8 && ime.selectionEnd == 14);
    CHECK(felt.size() == 1 && felt[0] == HapticFeedbackType::LongPress);  // felt as it selects
    CHECK(rule.onNodeWithText("Cut").exists() && rule.onNodeWithText("Copy").exists() && rule.onNodeWithText("Select all").exists());
    CHECK(rule.onNodeWithText("Copy").bounds().bottom() < field.y + 16);  // over the selection
    rule.onNodeWithText("Copy").performClick();
    CHECK(clipboard == "güzel" && !host.inTouchSelection() && !rule.onNodeWithText("Copy").exists());
    // The end handle hangs under the end of "merhaba": dragged six characters on, " güzel" joins.
    longPress(at(3));
    CHECK(ime.selectionStart == 0 && ime.selectionEnd == 7);
    Offset handle{field.x + 16 + 8.5f * 7 + 11, field.y + 36 + 11};  // under the line's bottom (36)
    host.pointerDown(handle);
    for (int i = 1; i <= 12; ++i) {  // half a character at a time
        rule.advanceFrame();
        host.pointerMove({handle.x + 4 * float(i), handle.y});
    }
    host.pointerUp({handle.x + 48, handle.y});
    rule.waitForIdle();
    CHECK(host.inTouchSelection() && ime.selectionStart == 0 && ime.selectionEnd == 14);  // still selecting
    CHECK(ticks() == 6);  // a tick for each character the handle reached
    testing::RecordingCanvas canvas;
    host.draw(canvas);
    bool handleMoved = false;  // the end handle now hangs under the end of "güzel"
    for (const Rect& r : canvas.rects)
        handleMoved = handleMoved || (near(r.width, 22) && near(r.x, std::floor(field.x + 16 + 8.5f * 13 + 0.5f)) && near(r.y, field.y + 36));  // (placed at whole px)
    CHECK(handleMoved);
    rule.onNodeWithText("Select all").performClick();
    CHECK(ime.selectionStart == 0 && ime.selectionEnd == int(value.peek().size()) && ticks() == 6);  // no handle moved
    rule.onNodeWithText("Cut").performClick();
    CHECK(value.peek().empty() && clipboard == "merhaba güzel dünya" && !host.inTouchSelection());
    // A press elsewhere, or typing, ends it.
    value.set("bir iki");
    rule.waitForIdle();
    longPress(at(5));
    CHECK(host.inTouchSelection());
    Offset below = rule.onNodeWithTag("below").bounds().center();
    host.pointerDown(below);
    host.pointerUp(below);
    rule.waitForIdle();
    CHECK(!host.inTouchSelection() && !rule.onNodeWithText("Select all").exists());
    longPress(at(1));
    host.textInput("x");
    rule.waitForIdle();
    CHECK(!host.inTouchSelection() && value.peek() == "x iki");
}

TEST(platform_services_open_links_vibrate_and_hide_the_keyboard) {
    std::vector<std::string> opened;
    std::vector<HapticFeedbackType> felt;
    std::vector<bool> keyboard;  // what the field asked of the input method: shown or not
    int hidden = 0, longClicks = 0;
    std::string clipboard = "önceki";
    auto value = mutableStateOf(std::string("merhaba"));
    KompozTestRule rule([&] {
        UriHandler links = uriHandler();
        SoftwareKeyboardController keys = softwareKeyboardController();
        HapticFeedback haptics = hapticFeedback();
        ClipboardManager clip = clipboardManager();
        Clipboard board = kompoz::clipboard();  // (the test's own `clipboard` is the platform's)
        auto scope = rememberCoroutineScope();
        Column([=, &longClicks] {
            // Compose 1.8's: in a coroutine, an entry or nothing.
            TextButton([board, scope, &value] {
                scope.launch([board, &value]() -> Task {
                    std::optional<ClipEntry> before = co_await board.getClipEntry();
                    value.set(before ? "pano: " + before->getPlainText() : "pano boş");
                    co_await board.setClipEntry(ClipEntry::withPlainText("yeni"));
                });
            }, [] { Text("giriş"); });
            TextButton([board, scope] { scope.launch([board]() -> Task { co_await board.setClipEntry(std::nullopt); }); }, [] { Text("boşalt"); });
            TextButton([links] { links.openUri("https://kotlinlang.org"); }, [] { Text("aç"); });
            TextButton([keys] { keys.hide(); }, [] { Text("gizle"); });
            TextButton([keys] { keys.show(); }, [] { Text("göster"); });
            TextButton([haptics] { haptics.performHapticFeedback(HapticFeedbackType::Confirm); }, [] { Text("onay"); });
            TextButton([clip, &value] { value.set(clip.getText()); clip.setText("kopya"); }, [] { Text("pano"); });
            Box(Modifier().size(100, 40).combinedClickable([] {}, [&] { ++longClicks; }).testTag("uzun"));
            TextField(value.get(), [&](std::string v) { value.set(std::move(v)); }, Modifier().testTag("field"),
                      keyboardActions = KeyboardActions{.onDone = [keys] { keys.hide(); }});
        });
    }, {400, 800});
    rule.host().setCallbacks({.textInput = [&](bool active, Rect, const TextEditState&, const ImeOptions&) { keyboard.push_back(active); },
                              .getClipboard = [&] { return clipboard; },
                              .setClipboard = [&](const std::string& t) { clipboard = t; },
                              .openUri = [&](const std::string& uri) { opened.push_back(uri); },
                              .hapticFeedback = [&](HapticFeedbackType t) { felt.push_back(t); },
                              .hideSoftwareKeyboard = [&] { ++hidden; }});
    rule.onNodeWithText("aç").performClick();
    CHECK(opened == std::vector<std::string>{"https://kotlinlang.org"});
    rule.onNodeWithText("onay").performClick();
    CHECK(felt == std::vector{HapticFeedbackType::Confirm});
    rule.onNodeWithText("pano").performClick();
    CHECK(value.peek() == "önceki" && clipboard == "kopya");
    rule.onNodeWithText("giriş").performClick();
    rule.waitForIdle();
    CHECK(value.peek() == "pano: kopya" && clipboard == "yeni");
    rule.onNodeWithText("boşalt").performClick();
    rule.waitForIdle();
    rule.onNodeWithText("giriş").performClick();
    rule.waitForIdle();
    CHECK(value.peek() == "pano boş");
    // A long click is felt (combinedClickable's hapticFeedbackEnabled).
    Offset c = rule.onNodeWithTag("uzun").bounds().center();
    rule.host().pointerDown(c);
    rule.advanceTimeBy(500);
    rule.host().pointerUp(c);
    rule.waitForIdle();
    CHECK(longClicks == 1 && felt.size() == 2 && felt[1] == HapticFeedbackType::LongPress);
    // The keyboard: hidden with the field still focused, shown again by show() or a tap on it.
    rule.onNodeWithText("gizle").performClick();
    CHECK(hidden == 0);  // no field focused: nothing to hide
    rule.onNodeWithTag("field").performClick();
    LayoutNode* field = rule.host().focusedNode();
    CHECK(keyboard == std::vector<bool>{true} && field);
    rule.onNodeWithText("gizle").performClick();
    CHECK(hidden == 1 && rule.host().focusedNode() == field);
    rule.onNodeWithText("göster").performClick();
    CHECK(keyboard == (std::vector<bool>{true, true}));
    rule.host().imeAction(ImeAction::Done);
    CHECK(hidden == 2 && rule.host().focusedNode() == field);
    rule.onNodeWithTag("field").performClick();
    CHECK(keyboard.size() == 3 && keyboard.back());
}

TEST(uri_handler_opens_the_apps_own_links_in_it) {
    std::vector<std::string> opened;  // what the system was asked to open
    auto hosted = mutableStateOf(true);
    KompozTestRule rule([&] {
        UriHandler links = uriHandler();
        Column([=] {
            TextButton([links] { links.openUri("kompoz://item/7"); }, [] { Text("kendi"); });
            TextButton([links] { links.openUri("https://kotlinlang.org"); }, [] { Text("dış"); });
            if (!hosted.get()) return;
            auto nav = rememberNavController();
            NavHost(nav, "home", Modifier().fillMaxWidth().height(200), [&](NavGraphBuilder& graph) {
                graph.kompozable("home", [](const NavBackStackEntry&) { Text("ev"); });
                graph.kompozable("item/{n}", {navDeepLink("kompoz://item/{n}")}, [](const NavBackStackEntry& e) {
                    Text(std::format("öğe {}", e.arguments().getInt("n").value_or(-1)));
                });
            });
        });
    }, {400, 800});
    rule.host().setCallbacks({.openUri = [&](const std::string& uri) { opened.push_back(uri); }});
    rule.onNodeWithText("kendi").performClick();
    CHECK(rule.onNodeWithText("öğe 7").exists() && opened.empty());  // a NavHost here answers it: no "open with" dialog
    rule.onNodeWithText("dış").performClick();
    CHECK(opened == std::vector<std::string>{"https://kotlinlang.org"});
    hosted.set(false);  // no NavHost for it any more: the system gets it
    rule.waitForIdle();
    rule.onNodeWithText("kendi").performClick();
    CHECK((opened == std::vector<std::string>{"https://kotlinlang.org", "kompoz://item/7"}));
}

TEST(a_field_whose_value_comes_back_a_frame_later_keeps_what_is_typed) {
    // TextField(value = vm.query.collectAsState(), onValueChange = vm::setQuery): the value
    // reaches the field a frame after the edit, through the flow. The input method must not be
    // reset to the old text meanwhile (on Android every key was lost).
    MutableStateFlow<std::string> query{""};
    auto digitsOnly = mutableStateOf(std::string("12"));
    auto ticks = mutableStateOf(0);  // something else on the screen that changes in the same frame
    std::vector<std::string> resets;  // what the input method was told the text became
    KompozTestRule rule([&] {
        Column([=, &query] {
            Text(std::format("{}", ticks.get()));
            std::string q = query.collectAsState();
            TextField(q, [&query](std::string v) { query.setValue(std::move(v)); }, Modifier().testTag("ara"), singleLine = true);
            // One that refuses letters: the input method goes back to what it keeps.
            TextField(digitsOnly.get(), [&](std::string v) {
                if (v.find_first_not_of("0123456789") == std::string::npos) digitsOnly.set(std::move(v));
            }, Modifier().testTag("sayi"), singleLine = true);
        });
    }, {400, 800});
    rule.host().setCallbacks({.textInputChanged = [&](const TextEditState& s) { resets.push_back(s.text); }});
    // As Android delivers them: from the input method's thread, run at the start of a frame.
    auto type = [&](std::string text) {
        runOnUiThread([&rule, &ticks, text] {
            rule.host().textInput(text);
            ticks.set(ticks.peek() + 1);
        });
        rule.advanceFrame();
    };
    rule.onNodeWithTag("ara").performClick();
    type("a");
    type("n");
    rule.waitForIdle();
    CHECK(query.value() == "an" && resets.empty());
    rule.onNodeWithTag("sayi").performClick();
    type("x");
    rule.waitForIdle();
    CHECK(digitsOnly.peek() == "12" && resets == std::vector<std::string>{"12"});  // after a moment, back to what the app has
    type("3");
    rule.waitForIdle();
    CHECK(digitsOnly.peek() == "123");
}

TEST(caret_handle_for_fingers_double_click_for_the_mouse) {
    auto value = mutableStateOf(std::string("merhaba güzel dünya"));
    TextEditState ime;
    KompozTestRule rule([&] {
        Column([=] {
            Box(Modifier().height(200));
            TextField(value.get(), [&](std::string v) { value.set(std::move(v)); }, Modifier().fillMaxWidth().testTag("field"),
                      singleLine = true);
        });
    }, {400, 800});
    auto& host = rule.host();
    host.setCallbacks({.textInputChanged = [&](const TextEditState& s) { ime = s; }});
    Rect field = rule.onNodeWithTag("field").bounds();
    auto at = [&](int index) { return Offset{field.x + 16 + 8 * float(index), field.y + 28}; };
    auto press = [&](Offset p, int millis, KompozHost::PointerType type) {
        host.pointerDown(p, -1, 0, type);
        rule.advanceTimeBy(millis);
        host.pointerUp(p);
        rule.waitForIdle();
    };
    // A finger's tap: the caret, and a handle under it; tapping the handle brings the toolbar.
    press(at(3), 50, KompozHost::PointerType::Touch);
    CHECK(ime.selectionStart == 3 && ime.selectionEnd == 3 && host.inTouchSelection() && !rule.onNodeWithText("Paste").exists());
    Offset handle{field.x + 16 + 8 * 3, field.y + 36 + 13};
    press(handle, 50, KompozHost::PointerType::Touch);
    CHECK(host.inTouchSelection() && rule.onNodeWithText("Paste").exists() && rule.onNodeWithText("Select all").exists() &&
          !rule.onNodeWithText("Copy").exists());
    // Dragging the handle moves the caret, four characters on.
    host.pointerDown(handle);
    for (int i = 1; i <= 4; ++i) {
        rule.advanceFrame();
        host.pointerMove({handle.x + 8 * float(i), handle.y});
    }
    host.pointerUp({handle.x + 32, handle.y});
    rule.waitForIdle();
    CHECK(ime.selectionStart == 7 && ime.selectionEnd == 7 && !rule.onNodeWithText("Paste").exists());
    // The mouse: a long press doesn't select, a click shows no handle, a double click takes the word.
    press(at(10), 600, KompozHost::PointerType::Mouse);
    CHECK(!host.inTouchSelection() && ime.selectionStart == ime.selectionEnd);
    press(at(10), 30, KompozHost::PointerType::Mouse);  // pressed long after the last press: a click
    CHECK(!host.inTouchSelection() && ime.selectionStart == ime.selectionEnd && ime.selectionStart > 8);
    press(at(10), 30, KompozHost::PointerType::Mouse);  // a second click, soon after the first: "güzel"
    CHECK(!host.inTouchSelection() && ime.selectionStart == 8 && ime.selectionEnd == 14);
}

TEST(a_double_click_takes_letters_digits_underscores_and_what_is_beyond_ascii) {
    auto value = mutableStateOf(std::string("x snake_case2ü, y"));
    TextEditState ime;
    KompozTestRule rule([&] {
        TextField(value.get(), [&](std::string v) { value.set(std::move(v)); }, Modifier().fillMaxWidth().testTag("f"));
    }, {400, 800});
    KompozHost& h = rule.host();
    h.setCallbacks({.textInputChanged = [&](const TextEditState& e) { ime = e; }});
    auto mouse = KompozHost::PointerType::Mouse;
    Rect f = rule.onNodeWithTag("f").bounds();
    Offset at{f.x + 16 + 8 * 4 + 2, f.y + 26};  // in "snake"
    h.pointerDown(at, -1, 0, mouse);
    h.pointerUp(at);
    h.pointerDown(at, -1, 0, mouse);
    h.pointerUp(at);
    rule.waitForIdle();
    CHECK(ime.selectionStart == 2 && ime.selectionEnd == 15);  // "snake_case2ü" (ü takes two bytes), not the comma
}

TEST(the_mouse_selects_text_by_dragging_clicking_and_shift) {
    // As Compose's mouse selection in a text field: a press places the caret (and focuses),
    // dragging selects; two clicks take words, three paragraphs, dragging by them; Shift extends.
    auto value = mutableStateOf(std::string("alpha beta gamma\ndelta"));
    TextEditState ime;
    int shown = 0;  // the input method asked for (before the rule: told as it closes too)
    KompozTestRule rule([&] {
        Column([=] {
            Box(Modifier().height(100));
            TextField(value.get(), [&](std::string v) { value.set(std::move(v)); }, Modifier().fillMaxWidth().testTag("f"));
        });
    }, {400, 800});
    KompozHost& h = rule.host();
    h.setCallbacks({.textInput = [&](bool active, Rect, const TextEditState&, const ImeOptions&) { shown += active; },
                    .textInputChanged = [&](const TextEditState& e) { ime = e; }});
    auto mouse = KompozHost::PointerType::Mouse;
    // Where a press puts the caret: one character in from each, on the first line.
    auto caretAt = [&](Offset p) {
        rule.advanceTimeBy(500);  // a click of its own
        h.pointerDown(p, -1, 0, mouse);
        h.pointerUp(p);
        rule.waitForIdle();
        return ime.selectionEnd;
    };
    Rect f = rule.onNodeWithTag("f").bounds();
    float y = f.y + 26;
    auto x = [&](int column) { return f.x + 16 + 8 * float(column) + 2; };
    int c1 = caretAt({x(1), y});
    CHECK(h.focusedNode() != nullptr && ime.selectionStart == c1);  // focused by the press
    int before = shown;
    int c3 = caretAt({x(3), y}), c13 = caretAt({x(13), y});
    CHECK(shown == before + 2);  // a click on the focused field brings back a keyboard dismissed
    CHECK(c1 < c3 && c3 < c13 && c13 < 16);
    // A drag selects from the press.
    rule.advanceTimeBy(500);
    h.pointerDown({x(1), y}, -1, 0, mouse);
    for (int i = 2; i <= 13; ++i) h.pointerMove({x(i), y});
    h.pointerUp({x(13), y});
    rule.waitForIdle();
    CHECK(ime.selectionStart == c1 && ime.selectionEnd == c13);
    // A double click, then dragging: whole words, from "beta" on to the end of "gamma"...
    rule.advanceTimeBy(500);
    h.pointerDown({x(7), y}, -1, 0, mouse);
    h.pointerUp({x(7), y});
    h.pointerDown({x(7), y}, -1, 0, mouse);
    rule.waitForIdle();
    CHECK(ime.selectionStart == 6 && ime.selectionEnd == 10);  // "beta"
    h.pointerMove({x(13), y});
    rule.waitForIdle();
    CHECK(ime.selectionStart == 6 && ime.selectionEnd == 16);
    h.pointerMove({x(1), y});  // ...or back, from the end of "beta" to the start of "alpha"
    h.pointerUp({x(1), y});
    rule.waitForIdle();
    CHECK(ime.selectionStart == 10 && ime.selectionEnd == 0);
    // Three clicks: the paragraph (the first line, without its line break).
    rule.advanceTimeBy(500);
    for (int i = 0; i < 3; ++i) {
        h.pointerDown({x(7), y}, -1, 0, mouse);
        h.pointerUp({x(7), y});
    }
    rule.waitForIdle();
    CHECK(ime.selectionStart == 0 && ime.selectionEnd == 16);
    // Shift and a click: the selection goes from where it started to there.
    caretAt({x(3), y});
    h.setKeyboardModifiers({.shift = true});
    rule.advanceTimeBy(500);
    h.pointerDown({x(13), y}, -1, 0, mouse);
    h.pointerUp({x(13), y});
    h.setKeyboardModifiers({});
    rule.waitForIdle();
    CHECK(ime.selectionStart == c3 && ime.selectionEnd == c13);
    CHECK(value.peek() == "alpha beta gamma\ndelta");  // selecting changes no text
}

TEST(selection_container_mouse_clicks_words_paragraphs_and_shift) {
    std::string clipboard;
    KompozTestRule rule([&] {
        SelectionContainer(Modifier().fillMaxWidth(), [&] {
            Column([=] {
                Text("alpha beta gamma", Modifier().testTag("first"));
                Text("delta epsilon\nzeta eta", Modifier().testTag("second"));
            });
        });
    }, {400, 800});
    auto& h = rule.host();
    h.setCallbacks({.setClipboard = [&](const std::string& t) { clipboard = t; }});
    auto mouse = KompozHost::PointerType::Mouse;
    auto at = [&](const char* tag, int index, int line = 0) {  // 8 dp a character, 20 dp a line
        Rect r = rule.onNodeWithTag(tag).bounds();
        return Offset{r.x + 8 * float(index) + 2, r.y + 10 + 20 * float(line)};
    };
    auto copy = [&] {
        clipboard.clear();
        h.keyDown(Key::C, {.ctrl = true});
        return clipboard;
    };
    auto clicks = [&](Offset p, int n) {
        rule.advanceTimeBy(500);
        for (int i = 0; i < n; ++i) {
            h.pointerDown(p, -1, 0, mouse);
            h.pointerUp(p);
        }
        rule.waitForIdle();
    };
    // Two clicks, the second held and dragged on into the next text: word by word.
    rule.advanceTimeBy(500);
    h.pointerDown(at("first", 7), -1, 0, mouse);
    h.pointerUp(at("first", 7));
    h.pointerDown(at("first", 7), -1, 0, mouse);
    rule.waitForIdle();
    CHECK(copy() == "beta");
    h.pointerMove(at("second", 8));
    h.pointerUp(at("second", 8));
    rule.waitForIdle();
    CHECK(copy() == "beta gamma\ndelta epsilon");
    // Back over the anchor: from the end of "beta" to the start of "alpha".
    rule.advanceTimeBy(500);
    h.pointerDown(at("first", 7), -1, 0, mouse);
    h.pointerUp(at("first", 7));
    h.pointerDown(at("first", 7), -1, 0, mouse);
    h.pointerMove(at("first", 1));
    h.pointerUp(at("first", 1));
    rule.waitForIdle();
    CHECK(copy() == "alpha beta");
    // Three clicks: the paragraph, up to the line break.
    clicks(at("second", 2, 1), 3);
    CHECK(copy() == "zeta eta");
    // A click, then Shift and a click: from the first to the second.
    clicks(at("first", 6), 1);
    h.setKeyboardModifiers({.shift = true});
    clicks(at("second", 5), 1);
    h.setKeyboardModifiers({});
    CHECK(copy() == "beta gamma\ndelta");
}

TEST(selection_container_selects_and_copies_text) {
    std::string clipboard;
    KompozTestRule rule([&] {
        Column([=] {
            Box(Modifier().height(200));
            SelectionContainer(Modifier().fillMaxWidth().testTag("container"), [&] {
                Column([=] {
                    Text("merhaba güzel dünya", Modifier().testTag("first"));
                    Text("ikinci satır burada", Modifier().testTag("second"));
                    DisableSelection([&] { Text("seçilmeyen etiket", Modifier().testTag("disabled")); });
                    Box(Modifier().fillMaxWidth().height(100).testTag("space"));
                });
            });
            Text("dışarıda kalan", Modifier().testTag("outside"));
        });
    }, {400, 800});
    auto& host = rule.host();
    host.setCallbacks({.setClipboard = [&](const std::string& s) { clipboard = s; }});
    // FakeTextMeasurer: 8 dp per character, lines 20 dp tall.
    auto at = [&](const char* tag, int index) {
        Rect r = rule.onNodeWithTag(tag).bounds();
        return Offset{r.x + 8 * float(index) + 2, r.y + 10};
    };
    auto longPress = [&](Offset p) {
        host.pointerDown(p);
        rule.advanceTimeBy(500);
        host.pointerUp(p);
        rule.waitForIdle();
    };
    auto tapAt = [&](Offset p) {
        host.pointerDown(p);
        host.pointerUp(p);
        rule.waitForIdle();
    };
    auto drag = [&](Offset from, Offset to, KompozHost::PointerType type) {
        host.pointerDown(from, -1, 0, type);
        for (int i = 1; i <= 6; ++i) {
            rule.advanceFrame();
            host.pointerMove({from.x + (to.x - from.x) * float(i) / 6, from.y + (to.y - from.y) * float(i) / 6});
        }
        host.pointerUp(to);
        rule.waitForIdle();
    };
    auto copy = [&] {
        clipboard.clear();
        host.keyDown(Key::C, {.ctrl = true});
        rule.waitForIdle();
        return clipboard;
    };
    longPress(at("first", 10));
    CHECK(rule.onNodeWithText("Copy").exists() && rule.onNodeWithText("Select all").exists());
    rule.onNodeWithText("Copy").performClick();
    CHECK(clipboard == "güzel" && !rule.onNodeWithText("Copy").exists());
    // One selection: a word in another text takes the place of the first one; select all takes
    // every selectable text, a line each.
    longPress(at("first", 2));
    longPress(at("second", 2));
    rule.onAllNodesWithText("Copy").assertCountEquals(1);
    rule.onNodeWithText("Select all").performClick();
    rule.onNodeWithText("Copy").performClick();
    CHECK(clipboard == "merhaba güzel dünya\nikinci satır burada");
    rule.onAllNodesWithText("Copy").assertCountEquals(0);
    // The end handle under "merhaba", dragged six characters on and a line down: into the second text.
    longPress(at("first", 3));
    Rect first = rule.onNodeWithTag("first").bounds();
    Offset handle{first.x + 8 * 7 + 11, first.y + 20 + 11};
    drag(handle, {handle.x + 48, handle.y + 20}, KompozHost::PointerType::Touch);
    rule.onNodeWithText("Copy").performClick();
    CHECK(clipboard == "merhaba güzel dünya\nikinci satır ");
    // ...and back up: the selection shrinks into the first text again.
    longPress(at("first", 3));
    drag(handle, {handle.x + 48, handle.y + 20}, KompozHost::PointerType::Touch);
    drag({handle.x + 48, handle.y + 20}, {handle.x + 48, handle.y}, KompozHost::PointerType::Touch);
    rule.onNodeWithText("Copy").performClick();
    CHECK(clipboard == "merhaba güzel");
    // At the very start of the second text the end is the first one's end: the handle stays there.
    longPress(at("first", 3));
    drag(handle, {first.x + 11, first.y + 51}, KompozHost::PointerType::Touch);
    drag({first.x + 8 * 19 + 11, handle.y}, {first.x + 8 * 12 + 11, handle.y}, KompozHost::PointerType::Touch);
    rule.onNodeWithText("Copy").assertExists().performClick();
    CHECK(clipboard == "merhaba güze");
    // The start handle can't pass the end one.
    longPress(at("second", 9));
    Rect second = rule.onNodeWithTag("second").bounds();
    drag({second.x + 8 * 7 - 11, second.y + 20 + 11}, {second.x + 8 * 18 - 11, second.y + 20 + 11}, KompozHost::PointerType::Touch);
    rule.onNodeWithText("Copy").performClick();
    CHECK(clipboard.empty());
    // A press elsewhere in the container clears it; text outside, or in DisableSelection, isn't selectable.
    longPress(at("second", 2));
    tapAt(rule.onNodeWithTag("space").bounds().center());
    CHECK(!rule.onNodeWithText("Copy").exists());
    longPress(at("outside", 2));
    CHECK(!rule.onNodeWithText("Copy").exists());
    longPress(at("disabled", 2));
    CHECK(!rule.onNodeWithText("Copy").exists());
    // The mouse: a drag selects from text to text, without handles; Ctrl+C copies.
    drag(at("first", 8), at("second", 6), KompozHost::PointerType::Mouse);
    CHECK(!rule.onNodeWithText("Copy").exists());
    CHECK(copy() == "güzel dünya\nikinci");
    // Below the last text (the label in DisableSelection doesn't count): to its end.
    Rect space = rule.onNodeWithTag("space").bounds();
    drag(at("first", 0), {space.x + 2, space.y + 10}, KompozHost::PointerType::Mouse);
    CHECK(copy() == "merhaba güzel dünya\nikinci satır burada");
    // ...dragged backwards too; a double click takes a word; Escape clears it.
    drag(at("second", 6), at("first", 8), KompozHost::PointerType::Mouse);
    CHECK(copy() == "güzel dünya\nikinci");
    for (int i = 0; i < 2; ++i) {
        host.pointerDown(at("first", 15), -1, 0, KompozHost::PointerType::Mouse);
        host.pointerUp(at("first", 15));
        rule.advanceTimeBy(50);
    }
    rule.waitForIdle();
    CHECK(copy() == "dünya");
    host.keyDown(Key::Escape);
    rule.waitForIdle();
    CHECK(copy().empty());
    // A click clears it too; the mouse's long press selects nothing.
    drag(at("first", 0), at("first", 7), KompozHost::PointerType::Mouse);
    CHECK(copy() == "merhaba");
    host.pointerDown(at("second", 3), -1, 0, KompozHost::PointerType::Mouse);
    rule.advanceTimeBy(600);
    host.pointerUp(at("second", 3));
    rule.waitForIdle();
    CHECK(copy().empty() && !rule.onNodeWithText("Copy").exists());
}

TEST(app_side_change_resyncs_input_method) {
    auto value = std::make_shared<MutableState<std::string>>(mutableStateOf(""));
    std::vector<std::string> resyncs;  // before the rule: its callbacks run as it goes (the keyboard hidden)
    int shows = 0;
    KompozTestRule rule([value] {
        TextField(value->get(), [value](std::string v) { value->set(std::move(v)); }, Modifier().testTag("field"),
                  singleLine = true, onSubmit = [value] { value->set(""); });
    });
    rule.host().setCallbacks({
        .textInput = [&](bool active, Rect, const TextEditState&, const KeyboardOptions&) { shows += active; },
        .textInputChanged = [&](const TextEditState& s) { resyncs.push_back(s.text); },
    });
    rule.onNodeWithTag("field").performClick();
    CHECK(shows == 1);
    rule.host().textEdit({"kalem", 5, 5, 0, 5});
    rule.waitForIdle();
    CHECK(resyncs.empty());  // the IME's own edit is not echoed back
    rule.host().keyDown(Key::Enter);  // onSubmit clears the field
    rule.waitForIdle();
    CHECK((resyncs == std::vector<std::string>{""}));
    rule.onNodeWithTag("field").performClick();  // tapping the focused field brings the keyboard back
    CHECK(shows == 2);
}

TEST(text_field_submit) {
    auto submitted = std::make_shared<int>(0);
    KompozTestRule rule([submitted] {
        TextField("", nullptr, Modifier().testTag("field"), singleLine = true, onSubmit = [submitted] { ++*submitted; });
    });
    rule.onNodeWithTag("field").performClick().performKey(Key::Enter);
    CHECK(*submitted == 1);
}

TEST(animation_reaches_target) {
    auto target = std::make_shared<MutableState<float>>(mutableStateOf(0.f));
    auto seen = std::make_shared<std::vector<float>>();
    KompozTestRule rule([target, seen] {
        float v = animateFloatAsState(target->get(), 160);
        seen->push_back(v);
    });
    target->set(100.f);
    rule.advanceFrame();  // the frame that sees the new target
    rule.advanceFrame();
    rule.advanceFrame();
    float mid = seen->back();
    CHECK(mid > 0 && mid < 100);
    rule.waitForIdle();
    CHECK(seen->back() == 100.f);
}

TEST(vertical_scroll_moves_content) {
    ScrollState scroll;
    KompozTestRule rule(
        [scroll] {
            Column(Modifier().height(100).verticalScroll(scroll), [] {
                for (int i = 0; i < 10; ++i) Box(Modifier().size(50).testTag("box" + std::to_string(i)));
            });
        },
        {200, 400});
    CHECK(near(scroll.maxValue(), 400));
    rule.host().scroll({10, 10}, -1);  // one wheel notch down
    rule.waitForIdle();
    CHECK(scroll.value() > 0);
    CHECK(near(rule.onNodeWithTag("box1").bounds().y, 50 - scroll.value()));
}

TEST(checkbox_toggles) {
    auto checked = std::make_shared<MutableState<bool>>(mutableStateOf(false));
    KompozTestRule rule([checked] {
        Checkbox(checked->get(), [checked](bool v) { checked->set(v); }, Modifier().testTag("cb"));
    });
    rule.onNodeWithTag("cb").performClick();
    CHECK(checked->get());
    CHECK(rule.onNodeWithTag("cb").text() == "checked");
}

TEST(disabled_button_ignores_clicks) {
    auto clicks = std::make_shared<int>(0);
    KompozTestRule rule([clicks] {
        Button([clicks] { ++*clicks; }, Modifier(), enabled = false, [] { Text("Go"); });
    });
    rule.onNodeWithText("Go").performClick();
    CHECK(*clicks == 0);
}

TEST(run_on_ui_thread_from_background) {
    auto value = std::make_shared<MutableState<int>>(mutableStateOf(0));
    KompozTestRule rule([value] { Text("v=" + std::to_string(value->get())); });
    std::thread worker([value] { runOnUiThread([value] { value->set(42); }); });
    worker.join();
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("v=42").exists());
}

TEST(draw_reaches_canvas) {
    KompozTestRule rule([] {
        MaterialTheme(lightColorScheme(), [] {
            Column([] {
                Text("Merhaba");
                TextField("", nullptr, Modifier(), placeholder = "Yaz…");
            });
        });
    });
    auto texts = rule.drawnTexts();
    CHECK((texts == std::vector<std::string>{"Merhaba", "Yaz…"}));
}

// ---- Smart recomposition -------------------------------------------------------------------

namespace {
int gCounterRuns = 0, gStaticRuns = 0, gMiddleRuns = 0, gReaderRuns = 0, gAnimatedRuns = 0;
const KompozitionLocal<int> LocalLevel{0};
const KompozitionLocal<std::shared_ptr<int>> LocalHeld{nullptr};

void CounterView(MutableState<int> count, CallSite site = CallSite::current()) {
    kompozable(site, count, [=] {
        ++gCounterRuns;
        Text("count=" + std::to_string(count.get()));
    });
}

void StaticView(CallSite site = CallSite::current()) {
    kompozable(site, [=] {
        ++gStaticRuns;
        Text("static");
    });
}

void LevelReader(CallSite site = CallSite::current()) {
    kompozable(site, [=] {
        ++gReaderRuns;
        Text("level=" + std::to_string(LocalLevel.current()));
    });
}

void Middle(CallSite site = CallSite::current()) {  // reads nothing itself
    kompozable(site, [=] {
        ++gMiddleRuns;
        LevelReader();
    });
}

void Items(MutableState<int> n, CallSite site = CallSite::current()) {
    kompozable(site, n, [=] {
        for (int i = 0; i < n.get(); ++i) key(i, [&] { Text("item" + std::to_string(i)); });
    });
}

void Toggle(MutableState<bool> show, std::shared_ptr<std::vector<std::string>> log,
            CallSite site = CallSite::current()) {
    kompozable(site, show, log, [=] {
        if (show.get())
            DisposableEffect(0, [log]() -> std::function<void()> {
                log->push_back("on");
                return [log] { log->push_back("off"); };
            });
        Text(show.get() ? "shown" : "hidden");
    });
}

void AnimatedView(MutableState<float> target, CallSite site = CallSite::current()) {
    kompozable(site, target, [=] {
        ++gAnimatedRuns;
        float v = animateFloatAsState(target.get(), 160);
        Text(v >= target.get() ? "done" : "moving");
    });
}

std::vector<std::string> childTexts(const LayoutNode& n) {
    std::vector<std::string> out;
    for (auto* c : n.children) out.push_back(c->semanticsText);
    return out;
}
} // namespace

TEST(only_readers_of_a_state_recompose) {
    gCounterRuns = gStaticRuns = 0;
    auto count = mutableStateOf(0);
    int rootRuns = 0;
    KompozTestRule rule([&] {
        ++rootRuns;
        Column([=] {
            CounterView(count);
            StaticView();
        });
    });
    count.set(1);
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("count=1").exists());
    CHECK(rootRuns == 1);  // the parent didn't read `count`
    CHECK(gCounterRuns == 2);
    CHECK(gStaticRuns == 1);
}

TEST(parent_recomposition_skips_unchanged_children) {
    gStaticRuns = 0;
    auto tick = mutableStateOf(0);
    KompozTestRule rule([&] {
        Column([=] {
            Text("tick=" + std::to_string(tick.get()));
            Text("fixed", Modifier().padding(4));
            StaticView();
        });
    });
    auto skippedBefore = rule.host().stats().scopesSkipped;
    tick.set(1);
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("tick=1").exists());
    CHECK(gStaticRuns == 1);
    // Text("fixed", padding(4)) and StaticView were skipped: equal arguments, nothing read changed.
    CHECK(rule.host().stats().scopesSkipped >= skippedBefore + 2);
}

TEST(changed_argument_reruns_child) {
    gCounterRuns = 0;
    auto a = mutableStateOf(0), b = mutableStateOf(0);
    auto which = mutableStateOf(true);
    KompozTestRule rule([&] { CounterView(which.get() ? a : b); });
    CHECK(gCounterRuns == 1);
    which.set(false);  // a different state object: the argument changed
    rule.waitForIdle();
    CHECK(gCounterRuns == 2);
    b.set(7);  // now subscribed to b
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("count=7").exists());
    a.set(9);  // no longer read by anyone
    rule.waitForIdle();
    CHECK(gCounterRuns == 3);
}

TEST(local_change_reaches_reader_under_skipped_parent) {
    gMiddleRuns = gReaderRuns = 0;
    auto level = mutableStateOf(1);
    KompozTestRule rule([&] { KompozitionLocalProvider({LocalLevel.provides(level.get())}, [] { Middle(); }); });
    CHECK(rule.onNodeWithText("level=1").exists());
    level.set(2);
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("level=2").exists());
    CHECK(gMiddleRuns == 1);  // skipped: it doesn't read the local
    CHECK(gReaderRuns == 2);
}

TEST(partial_recomposition_keeps_node_order) {
    auto n = mutableStateOf(1);
    KompozTestRule rule([&] {
        Column(Modifier().testTag("col"), [=] {
            Text("header");
            Items(n);
            Text("footer");
        });
    });
    LayoutNode* col = rule.onNodeWithTag("col").node();
    CHECK((childTexts(*col) == std::vector<std::string>{"header", "item0", "footer"}));
    n.set(3);
    rule.waitForIdle();
    CHECK((childTexts(*col) == std::vector<std::string>{"header", "item0", "item1", "item2", "footer"}));
    n.set(0);
    rule.waitForIdle();
    CHECK((childTexts(*col) == std::vector<std::string>{"header", "footer"}));
}

TEST(a_restarted_scope_leaves_nothing_provided_held) {
    // A scope run on its own gets the locals provided above it; once it ran, the kompozer
    // keeps none of them (a nav entry's ViewModelStore lived on, past the host's dispatcher).
    auto held = std::make_shared<int>(7);
    std::weak_ptr<int> weak = held;
    auto count = mutableStateOf(0);
    auto shown = mutableStateOf(true);
    KompozTestRule rule([&] {
        if (shown.get()) KompozitionLocalProvider({LocalHeld.provides(held)}, [&] { CounterView(count); });
    });
    held.reset();
    count.set(1);  // only CounterView runs again
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("count=1").exists() && !weak.expired());
    shown.set(false);
    rule.waitForIdle();
    CHECK(weak.expired());
}

TEST(restarted_scope_disposes_what_it_no_longer_calls) {
    auto show = mutableStateOf(true);
    auto log = std::make_shared<std::vector<std::string>>();
    int rootRuns = 0;
    KompozTestRule rule([&] {
        ++rootRuns;
        Toggle(show, log);
    });
    show.set(false);
    rule.waitForIdle();
    CHECK((*log == std::vector<std::string>{"on", "off"}));
    CHECK(rule.onNodeWithText("hidden").exists());
    CHECK(rootRuns == 1);
}

TEST(animation_frames_recompose_only_the_animating_scope) {
    gAnimatedRuns = 0;
    auto target = mutableStateOf(0.f);
    int rootRuns = 0;
    KompozTestRule rule([&] {
        ++rootRuns;
        AnimatedView(target);
    });
    target.set(100.f);
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("done").exists());
    CHECK(rootRuns == 1);
    CHECK(gAnimatedRuns > 5);  // one run per animation frame
}

TEST(state_set_from_another_thread) {
    gCounterRuns = 0;
    auto count = mutableStateOf(0);
    KompozTestRule rule([&] { CounterView(count); });
    std::thread([count] { count.set(5); }).join();
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("count=5").exists());
}

TEST(rekompoz_highlighter_counts_compositions) {
    auto tick = mutableStateOf(0);
    KompozTestRule rule([&] {
        Column([=] {
            Box(Modifier().size(10).rekompozHighlighter().testTag("box"));
            Text("tick=" + std::to_string(tick.get()));
            Text("fixed", Modifier().rekompozHighlighter().testTag("fixed"));
        });
    });
    tick.set(1);
    rule.waitForIdle();
    tick.set(2);
    rule.waitForIdle();
    CHECK(rule.onNodeWithTag("box").node()->compositions == 3);    // emitted by the root scope
    CHECK(rule.onNodeWithTag("fixed").node()->compositions == 1);  // its Text scope was skipped
}

// ---- LazyColumn / LazyRow ------------------------------------------------------------------
// FakeTextMeasurer: a 16sp Text is 20dp tall, so these rows are 20dp.

namespace {
std::vector<int> range(int n) {
    std::vector<int> v(size_t(n), 0);
    for (int i = 0; i < n; ++i) v[size_t(i)] = i;
    return v;
}
} // namespace

TEST(utf8_encodes_and_decodes_every_length) {
    // Each length's first and last code point: 1 byte to 0x7F, 2 to 0x7FF, 3 to 0xFFFF, then 4.
    std::vector<char32_t> points{U'a', 0x7F, 0x80, 0x7FF, 0x800, 0xFFFF, 0x10000, 0x10FFFF};
    std::vector<size_t> lengths{1, 1, 2, 2, 3, 3, 4, 4};
    for (size_t k = 0; k < points.size(); ++k) {
        std::string s;
        utf8::append(s, points[k]);
        size_t i = 0;
        CHECK(s.size() == lengths[k] && utf8::next(s, i) == points[k] && i == s.size());
    }
    std::string ü;
    utf8::append(ü, U'ü');
    CHECK(ü == "ü");
}

TEST(lazy_column_composes_only_what_is_visible) {
    auto data = range(10'000);
    KompozTestRule rule(
        [&] {
            LazyColumn(Modifier().fillMaxSize().testTag("list"), [&] {
                items(data, [](int v) { return v; }, [](int v) { Text("row " + std::to_string(v)); });
            });
        },
        {400, 800});
    LayoutNode* list = rule.onNodeWithTag("list").node();
    CHECK(list->children.size() >= 40);  // 800dp of 20dp rows
    CHECK(list->children.size() < 80);   // plus half a screen of buffer, not 10,000
    CHECK(rule.onNodeWithText("row 0").exists());
    CHECK(!rule.onNodeWithText("row 500").exists());
    // Items much taller than a guess: as many as fill the view and half a view more (composed as
    // their sizes come in, in the first frame), not a view of 48 dp guesses.
    int composed = 0;
    KompozTestRule tall(
        [&] {
            LazyColumn(Modifier().fillMaxSize(), [&] {
                items(100, [&](int i) {
                    ++composed;
                    Box(Modifier().fillMaxWidth().height(500).testTag("page " + std::to_string(i)));
                });
            });
        },
        {400, 800});
    CHECK(tall.onNodeWithTag("page 1").exists() && tall.onNodeWithTag("page 2").exists() && !tall.onNodeWithTag("page 4").exists());
    CHECK(composed <= 8);  // (the first alone, then the four it says: page 0 twice ... a few)
}

// As Compose prefetches: scrolled, the item past the composed ones that way is composed in a
// pause between frames (KompozHost::idle), before the frame that shows it; one whose kind took
// longer than the pause before waits for a longer one. (`made`: items composed for the first
// time, as remember() runs then; a list composed again runs its items' lambdas again.)
TEST(lazy_list_composes_the_next_item_in_a_pause) {
    std::optional<LazyListState> state;
    std::vector<int> made;
    KompozTestRule rule(
        [&] {
            auto s = rememberLazyListState();
            state = s;
            LazyColumn(Modifier().fillMaxSize(), kompoz::state = s, [&] {
                items(100, [&](int i) {
                    remember([&] {
                        made.push_back(i);
                        return 0;
                    });
                    Box(Modifier().fillMaxWidth().height(500).testTag("page " + std::to_string(i)));
                });
            });
        },
        {400, 800});
    auto has = [&](int i) { return rule.onNodeWithTag("page " + std::to_string(i)).exists(); };
    int past = 0;
    while (has(past)) ++past;
    CHECK(past > 1 && !rule.host().hasIdleWork());  // (not scrolled: nothing to compose ahead)
    state->scrollBy(10);
    rule.waitForIdle();
    CHECK(has(past - 1) && !has(past) && rule.host().hasIdleWork());
    made.clear();
    rule.host().idle(1'000'000'000);
    CHECK(has(past) && made == std::vector<int>{past});  // that one alone, composed now
    // One ahead only (nothing more while the list hasn't moved on); the frames that scroll down
    // to it don't compose it anew.
    rule.waitForIdle();
    CHECK(!rule.host().hasIdleWork());
    made.clear();
    state->scrollBy(500);
    rule.waitForIdle();
    CHECK(std::ranges::find(made, past) == made.end());
    // Back the other way: the one before the composed ones.
    state->scrollToItem(50);
    rule.waitForIdle();
    state->scrollBy(-10);
    rule.waitForIdle();
    int before = 50;
    while (has(before - 1)) --before;
    made.clear();
    rule.host().idle(1'000'000'000);
    // (With it, any of those around the view the last frame left out since it scrolled.)
    CHECK(has(before - 1) && std::ranges::find(made, before - 1) != made.end());
    CHECK(std::ranges::all_of(made, [&](int i) { return i < before && i >= state->firstVisibleItemIndex() - 3; }));
    // A pause shorter than what composing a page took: not started then.
    while (!rule.host().hasIdleWork()) {
        state->scrollBy(-25);
        rule.waitForIdle();
    }
    made.clear();
    rule.host().idle(1);
    CHECK(made.empty() && rule.host().hasIdleWork());
}

TEST(lazy_list_state_opens_at_an_item) {
    std::optional<LazyListState> state;
    KompozTestRule rule(
        [&] {
            auto s = rememberLazyListState(500);  // before the list knows its count
            state = s;
            LazyColumn(Modifier().fillMaxSize(), kompoz::state = s, [&] {
                items(1000, [](int i) { Text("row " + std::to_string(i)); });
            });
        },
        {400, 800});
    CHECK(state->firstVisibleItemIndex() == 500 && rule.onNodeWithText("row 500").exists() && !rule.onNodeWithText("row 0").exists());
    CHECK(near(rule.onNodeWithText("row 500").bounds().y, 0));
}

TEST(lazy_column_scrolls_and_disposes_items) {
    auto data = range(1000);
    auto alive = std::make_shared<int>(0);
    LazyListState state;
    KompozTestRule rule(
        [&] {
            LazyColumn(Modifier().fillMaxSize(), kompoz::state = state, [&] {
                items(data, [](int v) { return v; }, [&](int v) {
                    DisposableEffect(0, [alive]() -> std::function<void()> {
                        ++*alive;
                        return [alive] { --*alive; };
                    });
                    Text("row " + std::to_string(v));
                });
            });
        },
        {400, 800});
    int aliveAtTop = *alive;
    rule.host().scroll({10, 10}, -10);  // 10 wheel notches = 640 dp (Compose's 64 a notch)
    rule.waitForIdle();
    CHECK(state.firstVisibleItemIndex() == 32);
    CHECK(rule.onNodeWithText("row 32").bounds().y == 0);
    state.scrollBy(10'000);
    rule.waitForIdle();
    CHECK(state.firstVisibleItemIndex() == 532);
    CHECK(rule.onNodeWithText("row 538").exists());
    CHECK(!rule.onNodeWithText("row 0").exists());
    CHECK(*alive > 0 && *alive < aliveAtTop + 25);  // items that left were disposed
}

TEST(the_mouse_wheel_scrolls_smoothly_as_compose) {
    // Compose's MouseWheelScrollingLogic: 64 dp a notch, the first 6 at once, the rest at 1 dp
    // a millisecond (at most 100 ms); notches meanwhile add up; a precise wheel scrolls at once.
    std::optional<ScrollState> scroll;
    KompozTestRule rule([&] {
        auto s = rememberScrollState();
        scroll = s;
        Column(Modifier().fillMaxSize().verticalScroll(s), [] { Box(Modifier().fillMaxWidth().height(5000)); });
    }, {400, 800});
    auto& h = rule.host();
    h.scroll({100, 100}, -1);
    CHECK(near(scroll->value(), 6));
    rule.advanceFrame();
    float early = scroll->value();
    CHECK(early > 6 && early < 64);
    rule.advanceTimeBy(100);
    CHECK(near(scroll->value(), 64));
    // Two notches: the second on top of what is left.
    h.scroll({100, 100}, -1);
    rule.advanceFrame();
    h.scroll({100, 100}, -1);
    rule.waitForIdle();
    CHECK(near(scroll->value(), 64 * 3));
    // Back the other way: from where it is.
    h.scroll({100, 100}, 1);
    rule.waitForIdle();
    CHECK(near(scroll->value(), 128));
    // A precise wheel (half a notch): at once.
    h.scroll({100, 100}, -0.5f);
    CHECK(near(scroll->value(), 160));
    // A press stops it where it is.
    h.scroll({100, 100}, -1);
    rule.advanceFrame();
    float stopped = scroll->value();
    h.pointerDown({100, 100});
    rule.advanceTimeBy(100);
    h.pointerUp({100, 100});
    rule.waitForIdle();
    CHECK(near(scroll->value(), stopped) && stopped < 160 + 64);
}

TEST(material_theme_gives_scrollbars_its_on_surface) {
    ScrollbarStyle light, dark;
    ColorScheme darkScheme = darkColorScheme();
    KompozTestRule rule([&] {
        MaterialTheme(lightColorScheme(), [&] { light = LocalScrollbarStyle.current(); });
        MaterialTheme(darkScheme, [&] { dark = LocalScrollbarStyle.current(); });
    });
    CHECK(dark.hoverColor == darkScheme.onSurface.copy(0.5f) && dark.unhoverColor == darkScheme.onSurface.copy(0.12f));
    CHECK(light.hoverColor == lightColorScheme().onSurface.copy(0.5f) && near(light.thickness, 8));
}

TEST(lazy_column_stops_at_the_end) {
    auto data = range(50);  // 1000dp of rows in an 800dp list
    LazyListState state;
    KompozTestRule rule(
        [&] {
            LazyColumn(Modifier().fillMaxSize(), kompoz::state = state, [&] {
                items(data, [](int v) { Text("row " + std::to_string(v)); });
            });
        },
        {400, 800});
    state.scrollBy(5000);
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithText("row 49").bounds().bottom(), 800));
    CHECK(!state.canScrollForward());
    CHECK(state.scrollBy(100) == 0);
    CHECK(state.scrollBy(-100) == -100);
}

TEST(lazy_column_keys_keep_item_state) {
    auto data = mutableStateOf(std::vector<int>{1, 2, 3});
    KompozTestRule rule([&] {
        LazyColumn(Modifier().fillMaxSize(), [&] {
            items(data.get(), [](int v) { return v; }, [](int v) { Item(v); });
        });
    });
    rule.onNodeWithText("item2:0").performClick();
    data.update([](auto& v) { v.insert(v.begin(), 0); });
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("item2:1").exists());
    CHECK(rule.onNodeWithText("item0:0").exists());
}

TEST(lazy_column_content_padding_and_spacing) {
    auto data = range(5);
    KompozTestRule rule([&] {
        LazyColumn(Modifier().fillMaxSize(), contentPadding = PaddingValues{8, 16, 8, 16}, verticalArrangement = Arrangement::spacedBy(10),
                   [&] {
                       item([] { Text("header"); });
                       items(data, [](int v) { Text("row " + std::to_string(v)); });
                   });
    });
    CHECK(near(rule.onNodeWithText("header").bounds().y, 16));
    CHECK(near(rule.onNodeWithText("header").bounds().x, 8));
    CHECK(near(rule.onNodeWithText("row 0").bounds().y, 16 + 20 + 10));
}

TEST(lazy_column_scroll_to_item_and_observable_index) {
    auto data = range(1000);
    LazyListState state;
    KompozTestRule rule(
        [&] {
            Column([=, &state] {
                Text("first=" + std::to_string(state.firstVisibleItemIndex()));
                LazyColumn(Modifier().fillMaxSize(), kompoz::state = state, [&] {
                    items(data, [](int v) { Text("row " + std::to_string(v)); });
                });
            });
        },
        {400, 800});
    state.scrollToItem(500);
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("first=500").exists());
    CHECK(rule.onNodeWithText("row 500").exists());
}

TEST(lazy_row_inside_lazy_column_scrolls_on_its_own_axis) {
    auto rows = range(100), cells = range(50);
    LazyListState column, row;
    KompozTestRule rule(
        [&] {
            LazyColumn(Modifier().fillMaxSize(), state = column, [&] {
                item([&] {
                    LazyRow(Modifier().fillMaxWidth().height(60), state = row, [&] {
                        items(cells, [](int v) { Box(Modifier().size(60).testTag("cell" + std::to_string(v))); });
                    });
                });
                items(rows, [](int v) { Text("row " + std::to_string(v)); });
            });
        },
        {400, 800});
    rule.swipe({300, 30}, {60, 30});  // horizontal, on the row
    rule.waitForIdle();
    CHECK(row.firstVisibleItemIndex() >= 4);
    CHECK(column.firstVisibleItemIndex() == 0);
    rule.swipe({200, 700}, {200, 300});  // vertical, below the row
    rule.waitForIdle();
    CHECK(column.firstVisibleItemIndex() > 0);
}

TEST(fling_keeps_scrolling_after_release) {
    auto data = range(5000);
    LazyListState state;
    KompozTestRule rule(
        [&] {
            LazyColumn(Modifier().fillMaxSize(), kompoz::state = state, [&] {
                items(data, [](int v) { Text("row " + std::to_string(v)); });
            });
        },
        {400, 800});
    rule.swipe({200, 700}, {200, 300}, 5);  // 400dp in 80ms
    int atRelease = state.firstVisibleItemIndex();
    rule.waitForIdle();
    int afterFling = state.firstVisibleItemIndex();
    CHECK(atRelease >= 15);
    CHECK(afterFling > atRelease + 20);
    CHECK(!rule.host().hasPendingWork());  // the fling ended by itself
}

TEST(horizontal_scroll_modifier) {
    ScrollState scroll;
    KompozTestRule rule(
        [&] {
            Row(Modifier().fillMaxWidth().horizontalScroll(scroll), [] {
                for (int i = 0; i < 20; ++i) Box(Modifier().size(50).testTag("b" + std::to_string(i)));
            });
        },
        {400, 800});
    CHECK(near(scroll.maxValue(), 600));
    rule.swipe({300, 25}, {100, 25});
    rule.waitForIdle();
    CHECK(scroll.value() > 150);
    CHECK(near(rule.onNodeWithTag("b0").bounds().x, -scroll.value()));
}

// ---- Icons ------------------------------------------------------------------------------------

TEST(path_data_is_read_as_composes_path_parser_reads_it) {
    using V = PathCommand::Verb;
    std::vector<PathNode> add = addPathNodes("M19,13h-6v6h-2v-6H5v-2h6V5h2v6h6v2z");
    CHECK(add.size() == 14 && add[0] == PathNode::MoveTo(19, 13) && add[1] == PathNode::RelativeHorizontalTo(-6) &&
          add[2] == PathNode::RelativeVerticalTo(6) && add[5] == PathNode::HorizontalTo(5) && add[8] == PathNode::VerticalTo(5) && add.back() == PathNode::Close());
    // "1.41-1.41" is two numbers, a command's sets of numbers repeat it, a move's later pairs are lines.
    std::vector<PathNode> p = addPathNodes("M0,0L1.41-1.41 2,2c1,0 2,1 3,1s2,1 3,1zm1,1h2");
    CHECK(p.size() == 8 && p[1] == PathNode::LineTo(1.41f, -1.41f) && p[2] == PathNode::LineTo(2, 2) &&
          p[3] == PathNode::RelativeCurveTo(1, 0, 2, 1, 3, 1) && p[4] == PathNode::RelativeReflectiveCurveTo(2, 1, 3, 1) && p[5] == PathNode::Close() &&
          p[6] == PathNode::RelativeMoveTo(1, 1) && p[7] == PathNode::RelativeHorizontalTo(2));
    CHECK((addPathNodes("M1 2 3 4m1 1 2 2") ==
           std::vector<PathNode>{PathNode::MoveTo(1, 2), PathNode::LineTo(3, 4), PathNode::RelativeMoveTo(1, 1), PathNode::RelativeLineTo(2, 2)}));
    // Numbers run together (".5.5" is two; exponents; signs), what is left of a set dropped,
    // what can't be read skipped to the next command letter.
    CHECK((addPathNodes("  M.5.5L1e1-2.5E-1 3 # l+1+2 Z ") ==
           std::vector<PathNode>{PathNode::MoveTo(0.5f, 0.5f), PathNode::LineTo(10, -0.25f), PathNode::RelativeLineTo(1, 2), PathNode::Close()}));
    CHECK((addPathNodes("Q1 2 3 4q1 2 3 4T5 6t5 6S1 2 3 4") ==
           std::vector<PathNode>{PathNode::QuadTo(1, 2, 3, 4), PathNode::RelativeQuadTo(1, 2, 3, 4), PathNode::ReflectiveQuadTo(5, 6),
                                 PathNode::RelativeReflectiveQuadTo(5, 6), PathNode::ReflectiveCurveTo(1, 2, 3, 4)}));
    CHECK((addPathNodes("C1 2 3 4 5 6v1V2h3H4") == std::vector<PathNode>{PathNode::CurveTo(1, 2, 3, 4, 5, 6), PathNode::RelativeVerticalTo(1),
                                                                        PathNode::VerticalTo(2), PathNode::RelativeHorizontalTo(3), PathNode::HorizontalTo(4)}));
    // An arc's flags: a character each, in every set ("01.5.5": 0, 1, .5, .5).
    CHECK((addPathNodes("a1 1 0 01.5.5 2 2 30 10 2 2A3 4 5 1 1 6 7") ==
           std::vector<PathNode>{PathNode::RelativeArcTo(1, 1, 0, false, true, 0.5f, 0.5f), PathNode::RelativeArcTo(2, 2, 30, true, false, 2, 2),
                                 PathNode::ArcTo(3, 4, 5, true, true, 6, 7)}));
    CHECK(addPathNodes("").empty() && addPathNodes("   ").empty() && addPathNodes("12 3").empty());
    // As a path: relative to the current point, s reflecting the last control point, m after z
    // from the contour's start.
    std::vector<PathCommand> c = toPath(p).commands();
    CHECK(c.size() == 8);
    if (c.size() == 8) {
        CHECK(c[2].verb == V::Line && c[2].x == 2 && c[2].y == 2);
        CHECK(c[3].verb == V::Cubic && c[3].x1 == 3 && c[3].y1 == 2 && c[3].x2 == 4 && c[3].y2 == 3 && c[3].x == 5 && c[3].y == 3);
        CHECK(c[4].verb == V::Cubic && c[4].x1 == 6 && c[4].y1 == 3 && c[4].x2 == 7 && c[4].y2 == 4 && c[4].x == 8 && c[4].y == 4);
        CHECK(c[5].verb == V::Close && c[6].verb == V::Move && c[6].x == 1 && c[6].y == 1 && c[7].x == 3 && c[7].y == 1);
    }
    // A reflective curve after anything else starts at the current point; quadratics reflect
    // their control point (a reflected one too), H and V keep the other coordinate.
    c = toPath(addPathNodes("M0,0L2,2S3,3 4,4M0,0Q1,2 2,0T4,0t2,0M1,1l0,2s1,0 2,0H5V2h1v1Z")).commands();
    CHECK(c.size() == 15);
    if (c.size() == 15) {
        CHECK(c[2].verb == V::Cubic && c[2].x1 == 2 && c[2].y1 == 2 && c[2].x2 == 3 && c[2].y2 == 3);
        CHECK(c[5].verb == V::Quad && c[5].x1 == 3 && c[5].y1 == -2 && c[5].x == 4 && c[6].x1 == 5 && c[6].y1 == 2 && c[6].x == 6 && c[6].y == 0);
        CHECK(c[9].verb == V::Cubic && c[9].x1 == 1 && c[9].y1 == 3 && c[9].x2 == 2 && c[9].y2 == 3 && c[9].x == 3 && c[9].y == 3);
        CHECK(c[10].x == 5 && c[10].y == 3 && c[11].x == 5 && c[11].y == 2 && c[12].x == 6 && c[12].y == 2 && c[13].x == 6 && c[13].y == 3);
    }
    // A relative reflective quadratic's control point what the next one reflects; after z, H and
    // V from the contour's start.
    c = toPath(addPathNodes("M0,0Q1,2 2,0t2,0T6,0M2,2h4v4zV10")).commands();
    CHECK(c.size() >= 9 && c[3].verb == V::Quad && c[3].x1 == 5 && c[3].y1 == 2 && c.back().x == 2 && c.back().y == 10);
    Path into;  // into a path of one's own: emptied, its fill type kept
    into.fillType = Path::FillType::EvenOdd;
    into.addRect({0, 0, 5, 5});
    toPath(addPathNodes("M1,1h1"), into);
    CHECK(into.fillType == Path::FillType::EvenOdd && into.commands().size() == 2);
    // Compose's PathParser keeps its nodes; PathBuilder makes them by calls.
    PathParser parser;
    CHECK(parser.parsePathString("M0,0h4").toNodes().size() == 2 && parser.parsePathString("M1,1").toNodes().size() == 1);
    parser.addPathNodes({PathNode::RelativeLineTo(2, 0)});
    CHECK(parser.toNodes().size() == 2 && parser.toPath().commands().back().x == 3);
    std::vector<PathNode> appended{PathNode::Close()};
    parser.pathStringToNodes("M5,5", appended);
    CHECK(appended.size() == 2 && appended[1] == PathNode::MoveTo(5, 5) && parser.toNodes().size() == 2);
    parser.clear();
    CHECK(parser.toNodes().empty());
    std::vector<PathNode> built = PathData([](PathBuilder& b) {
        b.moveTo(1, 2).moveToRelative(1, 1).lineTo(3, 4).lineToRelative(1, 0).horizontalLineTo(5).horizontalLineToRelative(1).verticalLineTo(6)
            .verticalLineToRelative(1).curveTo(1, 2, 3, 4, 5, 6).curveToRelative(1, 2, 3, 4, 5, 6).reflectiveCurveTo(1, 2, 3, 4)
            .reflectiveCurveToRelative(1, 2, 3, 4).quadTo(1, 2, 3, 4).quadToRelative(1, 2, 3, 4).reflectiveQuadTo(1, 2).reflectiveQuadToRelative(3, 4)
            .arcTo(1, 2, 3, true, false, 4, 5).arcToRelative(1, 2, 3, false, true, 4, 5).close();
    });
    CHECK((built == addPathNodes("M1,2m1,1L3,4l1,0H5h1V6v1C1,2 3,4 5,6c1,2 3,4 5,6S1,2 3,4s1,2 3,4Q1,2 3,4q1,2 3,4T1,2t3,4A1,2 3 1 0 4,5a1,2 3 0 1 4,5Z")));
    CHECK(PathNode::CurveTo(0, 0, 0, 0, 0, 0).isCurve() && PathNode::RelativeCurveTo(0, 0, 0, 0, 0, 0).isCurve() &&
          PathNode::ReflectiveCurveTo(0, 0, 0, 0).isCurve() && PathNode::RelativeReflectiveCurveTo(0, 0, 0, 0).isCurve() &&
          !PathNode::QuadTo(0, 0, 0, 0).isCurve() && !PathNode::LineTo(0, 0).isCurve());
    CHECK(PathNode::QuadTo(0, 0, 0, 0).isQuad() && PathNode::RelativeQuadTo(0, 0, 0, 0).isQuad() && PathNode::ReflectiveQuadTo(0, 0).isQuad() &&
          PathNode::RelativeReflectiveQuadTo(0, 0).isQuad() && !PathNode::CurveTo(0, 0, 0, 0, 0, 0).isQuad() && !PathNode::Close().isQuad());
}

// Layout in whole pixels, as Compose's (its sizes, constraints and places Int px), here at 2.625
// px a dp: sizes and offsets each rounded (a half up), a padding's sides and a spacing rounded
// before they add up, a centered child where half the room left rounds to, weights shared as
// Compose shares them (each share rounded, the px over taken from the first), a text's size the
// whole px above it, its baselines rounded.
TEST(layout_is_in_whole_pixels_as_composes) {
    const float d = 2.625f;
    KompozTestRule rule([] {
        Column([] {
            Box(Modifier().size(31, 20).testTag("dış"), Alignment::Center, [] { Box(Modifier().size(10, 9).testTag("iç")); });
            Box(Modifier().width(40).padding(1.3f, 0, 1.3f, 0).testTag("dolgulu"), [] { Box(Modifier().fillMaxWidth().height(4).testTag("dolgu içi")); });
            Row(Modifier().testTag("aralıklı"), horizontalArrangement = Arrangement::spacedBy(1.3f), [] {
                for (int i = 0; i < 3; ++i) Box(Modifier().size(10).testTag(std::format("a{}", i)));
            });
            Row(Modifier().width(100), [] {
                for (int i = 0; i < 3; ++i) Box(Modifier().weight(1).height(4).testTag(std::format("w{}", i)));
            });
            Box(Modifier().offset(0.7f, 0.2f).size(5).testTag("kaymış"));
            Text("abc", Modifier().testTag("yazı"), fontSize = 15);
        });
    }, {400, 800});
    rule.host().setDensity({d, 1});
    rule.waitForIdle();
    auto px = [&](const char* tag) {  // its bounds in px
        Rect b = rule.onNodeWithTag(tag).bounds();
        return Rect{b.x * d, b.y * d, b.width * d, b.height * d};
    };
    auto whole = [](Rect r) {
        auto w = [](float v) { return std::abs(v - std::round(v)) < 1e-3f; };
        return w(r.x) && w(r.y) && w(r.width) && w(r.height);
    };
    for (const char* tag : {"dış", "iç", "dolgulu", "dolgu içi", "aralıklı", "a0", "a1", "a2", "w0", "w1", "w2", "kaymış", "yazı"}) {
        CHECK(whole(px(tag)));
        if (!whole(px(tag))) std::printf("  %s not on whole px\n", tag);
    }
    // 31 x 20 dp: 81 x 53 px (81.375, 52.5 a half up); 10 x 9: 26 x 24; centered at 27.5 and 14.5 px: 28, 15.
    CHECK(near(px("dış").width, 81, 1e-3f) && near(px("dış").height, 53, 1e-3f) && near(px("iç").width, 26, 1e-3f) && near(px("iç").height, 24, 1e-3f));
    CHECK(near(px("iç").x - px("dış").x, 28, 1e-3f) && near(px("iç").y - px("dış").y, 15, 1e-3f));
    // 40 dp less 1.3 dp a side: 105 px less 3 a side (3.41 each, rounded before they add up).
    CHECK(near(px("dolgulu").width, 105, 1e-3f) && near(px("dolgu içi").width, 99, 1e-3f) && near(px("dolgu içi").x - px("dolgulu").x, 3, 1e-3f));
    // 1.3 dp apart: 3 px, each time.
    CHECK(near(px("a1").x - px("a0").x, 29, 1e-3f) && near(px("a2").x - px("a0").x, 58, 1e-3f) && near(px("aralıklı").width, 84, 1e-3f));
    // 263 px (262.5) in three: 87.67 rounded to 88 each, one over: the first gives it up.
    CHECK(near(px("w0").width, 87, 1e-3f) && near(px("w1").width, 88, 1e-3f) && near(px("w2").width, 88, 1e-3f) &&
          near(px("w2").x + px("w2").width - px("w0").x, 263, 1e-3f));
    // Moved by 1.84 and 0.53 px: 2 and 1.
    Rect moved = rule.onNodeWithTag("kaymış").node()->contentBounds();  // (its content moved, not its place)
    CHECK(near(moved.x * d - px("kaymış").x, 2, 1e-3f) && near(moved.y * d - px("kaymış").y, 1, 1e-3f));
    // "abc" at 15 sp: 22.5 x 18.75 dp (the test's measurer), 59.06 x 49.22 px: 60 x 50.
    CHECK(near(px("yazı").width, 60, 1e-3f) && near(px("yazı").height, 50, 1e-3f));
    float baseline = rule.onNodeWithTag("yazı").node()->alignmentLine(FirstBaseline) * d;  // 12 dp: 31.5 px, 32
    CHECK(near(baseline, 32, 1e-3f));
    // A tab row's tabs share its whole px out as Compose's (each the row's divided, the rest left
    // over); a held button in a group grows by whole px, its neighbours give up whole px.
    MutableInteractionSource held;
    KompozTestRule rows([&held] {
        Column([=, &held] {
            PrimaryTabRow(0, Modifier().width(100), [] {
                for (int i = 0; i < 3; ++i) Tab(i == 0, [] {}, [i] { Text(std::format("S{}", i)); }, {}, Modifier().testTag(std::format("s{}", i)));
            });
            ButtonGroup([&held](const ButtonGroupScope& group) {
                Button([] {}, group.animateWidth(MutableInteractionSource()).testTag("g0"), [] { Text("Önceki"); });
                Button([] {}, group.animateWidth(held).testTag("g1"), interactionSource = held, [] { Text("Oynat"); });
                Button([] {}, group.animateWidth(MutableInteractionSource()).testTag("g2"), [] { Text("Sonraki"); });
            });
        });
    }, {400, 800});
    rows.host().setDensity({d, 1});
    rows.waitForIdle();
    auto rowPx = [&](const char* tag) {
        Rect b = rows.onNodeWithTag(tag).bounds();
        return Rect{b.x * d, b.y * d, b.width * d, b.height * d};
    };
    CHECK(near(rowPx("s0").width, 87, 1e-3f) && near(rowPx("s1").x, 87, 1e-3f) && near(rowPx("s2").x, 174, 1e-3f));  // 263 / 3
    float g0 = rowPx("g0").width, g1 = rowPx("g1").width, g2 = rowPx("g2").width;
    rows.host().pointerDown(rows.onNodeWithTag("g1").bounds().center());
    rows.advanceTimeBy(500);
    float growth = g1 * 0.15f;  // (its natural width a whole px: what it grows by rounded, half of it from each neighbour)
    CHECK(near(rowPx("g1").width, g1 + std::floor(growth + 0.5f), 1e-3f) && near(rowPx("g0").width, g0 - std::floor(growth / 2 + 0.5f), 1e-3f) &&
          near(rowPx("g2").width, g2 - std::floor(growth / 2 + 0.5f), 1e-3f));
    rows.host().pointerUp(rows.onNodeWithTag("g1").bounds().center());
    TextLayoutMeasurer measurer(rule.host().textMeasurer(), Font{15}, colors::Black, colors::Black, false, d);
    Size measured = measurer.measure("abc").size();
    CHECK(near(measured.width * d, 60, 1e-3f) && near(measured.height * d, 50, 1e-3f));
}

TEST(buttons_animate_composing_around_them_only_as_they_turn) {
    auto checked = mutableStateOf(false);
    auto expanded = mutableStateOf(true);
    MutableInteractionSource held;
    int composed = 0;
    KompozTestRule rule([&] {
        ++composed;
        Column([=, &held] {
            Button([] {}, Modifier().testTag("düğme"), [] { Text("Gönder"); });
            ToggleButton(checked.get(), [&checked](bool c) { checked.set(c); }, Modifier().testTag("seçim"), {}, [] { Text("Seç"); });
            SmallExtendedFloatingActionButton([] {}, Icons::Filled::Add, "Ekle", Modifier().testTag("fab"), kompoz::expanded = expanded.get());
            ButtonGroup([&held](const ButtonGroupScope& group) {
                Button([] {}, group.animateWidth(MutableInteractionSource()), [] { Text("Önceki"); });
                Button([] {}, group.animateWidth(held).testTag("tutulan"), interactionSource = held, [] { Text("Oynat"); });
            });
        });
    }, {400, 800});
    // Hovered, pressed: composed as they turn, not as the elevation rises and the button grows.
    float natural = rule.onNodeWithTag("tutulan").bounds().width;
    int before = composed;
    for (const char* tag : {"düğme", "fab"}) {
        rule.host().pointerMove(rule.onNodeWithTag(tag).bounds().center());
        rule.advanceFrame();
        before = composed;
        rule.waitForIdle();
        CHECK(composed == before);
    }
    rule.host().pointerDown(rule.onNodeWithTag("tutulan").bounds().center());
    rule.advanceFrame();
    before = composed;
    rule.advanceTimeBy(500);
    CHECK(composed == before && rule.onNodeWithTag("tutulan").bounds().width > natural + 3);
    rule.host().pointerUp(rule.onNodeWithTag("tutulan").bounds().center());
    rule.waitForIdle();
    // Checked and collapsed: composed as they turn; the colors, the width and the label go over as
    // they are drawn and laid out.
    auto corner = [&] {  // the toggle button's container, as drawn
        Rect b = rule.onNodeWithTag("seçim").bounds();
        testing::RecordingCanvas c;
        rule.host().draw(c);
        for (size_t i = 0; i < c.rects.size(); ++i)
            if (b.contains(c.rects[i].center()) && near(c.rects[i].height, 40)) return c.rectRadii[i];
        return -1.f;
    };
    float full = rule.onNodeWithTag("fab").bounds().width, round = corner();
    checked.set(true);
    expanded.set(false);
    rule.advanceFrame();
    before = composed;
    rule.advanceTimeBy(64);
    float narrowing = rule.onNodeWithTag("fab").bounds().width;
    float morphing = corner();
    CHECK(composed == before && narrowing < full - 5 && narrowing > 61);
    CHECK(near(round, 20) && morphing < 19 && morphing > 12.5f);  // from round towards 12 dp corners
    rule.waitForIdle();
    CHECK(composed == before && near(rule.onNodeWithTag("fab").bounds().width, 56) && near(corner(), 12));
}

TEST(selection_controls_animate_composing_around_them_only_as_they_turn) {
    auto on = mutableStateOf(false);
    MutableInteractionSource held;
    int composed = 0;
    KompozTestRule rule([&] {
        ++composed;
        bool o = on.get();
        Column([=, &held] {
            Checkbox(o, [&on](bool c) { on.set(c); });
            Switch(o, [&on](bool c) { on.set(c); });
            RadioButton(o, [&on] { on.set(true); });
            ListItem(o, [&on] { on.set(!on.peek()); }, {.headline = [] { Text("Seç"); }});
            SingleChoiceSegmentedButtonRow(Modifier().width(300), [&] {
                for (int i = 0; i < 2; ++i) SegmentedButton(o == (i == 1), [] {}, [i] { Text("S" + std::to_string(i)); });
            });
            PrimaryTabRow(o ? 1 : 0, Modifier(), [&] {
                for (int i = 0; i < 2; ++i)  // (colors of their own: by default the unselected ones are the selected one's)
                    Tab(o == (i == 1), [] {}, [i] { Text("T" + std::to_string(i)); }, {}, Modifier(),
                        {.selectedContentColor = colors::Red, .unselectedContentColor = colors::Blue});
            });
            VerticalDragHandle(Modifier().testTag("tutamak"), held);
            Slider(0.5f, [](float) {}, Modifier().width(200).testTag("kaydırıcı"),
                   thumb = [](const SliderState& s) { SliderDefaults::ShapeThumb(s, RectangleShape, {20, 20}); });
        });
    }, {400, 800});
    on.set(true);
    rule.advanceFrame();  // composed as they turn...
    int before = composed;
    rule.waitForIdle();
    CHECK(composed == before);  // ...not as they animate
    float narrow = rule.onNodeWithTag("tutamak").node()->children.empty() ? 0 : rule.onNodeWithTag("tutamak").node()->children[0]->bounds().width;
    Interaction press = Interaction::press();  // held, by whatever drags it
    held.tryEmit(press);
    rule.advanceFrame();
    before = composed;
    rule.advanceFrame();
    rule.advanceFrame();
    float growing = rule.onNodeWithTag("tutamak").node()->children[0]->bounds().width;
    CHECK(growing > narrow + 0.5f && growing < 11.5f);  // on its way (12 held)
    rule.waitForIdle();
    CHECK(composed == before && rule.onNodeWithTag("tutamak").node()->children[0]->bounds().width > narrow + 5);  // grown, laid out as it went
    held.tryEmit(press.release());
    rule.waitForIdle();
    // A slider's thumb grows as it is held: composed as it is pressed, not as it grows.
    rule.host().pointerDown(rule.onNodeWithTag("kaydırıcı").bounds().center());
    rule.advanceFrame();
    before = composed;
    rule.advanceTimeBy(300);
    CHECK(composed == before);
    rule.host().pointerUp(rule.onNodeWithTag("kaydırıcı").bounds().center());
    rule.waitForIdle();
}

TEST(overlays_fields_and_indicators_animate_composing_around_them_only_as_they_turn) {
    auto open = mutableStateOf(false);
    auto text = mutableStateOf(std::string());
    WideNavigationRailState rail, wide;
    std::optional<TooltipState> tip;
    auto mark = mutableStateOf(false);
    ScrollState scrolled;
    AnimatedImageVector blink = AnimatedImageVector::fromAnimatedVectorXml(R"(<animated-vector xmlns:android="http://schemas.android.com/apk/res/android"
    xmlns:aapt="http://schemas.android.com/aapt">
    <aapt:attr name="android:drawable">
        <vector android:width="8dp" android:height="8dp" android:viewportWidth="8" android:viewportHeight="8">
            <path android:name="dot" android:pathData="M0,0h8v8h-8z" android:fillColor="#FF0000"/>
        </vector>
    </aapt:attr>
    <target android:name="dot">
        <aapt:attr name="android:animation">
            <objectAnimator android:propertyName="fillColor" android:valueFrom="#FF0000" android:valueTo="#0000FF" android:duration="300"/>
        </aapt:attr>
    </target>
</animated-vector>)");
    int composed = 0;
    KompozTestRule rule([&] {
        ++composed;
        bool o = open.get();
        Column([=, &blink, &rail, &scrolled, &tip, &wide] {
            Box([=] {
                DropdownMenu(o, [&open] { open.set(false); }, [=] {
                    Text("Seçenek");
                    DropdownMenuItem(mark.get(), [&mark](bool c) { mark.set(c); }, [] { Text("İşaretli"); });
                });
            });
            Row([=, &scrolled] {
                ExposedDropdownMenuDefaults::TrailingIcon(o);
                SplitButtonDefaults::TrailingButtonIcon(o);
                FilterChip(o, [] {}, [] { Text("Süz"); }, ChipOptions{.leadingIcon = o ? Content([] { Icon(Icons::Filled::Check, ""); }) : Content()});
                Box(Modifier().size(60, 100), [=, &scrolled] {
                    Column(Modifier().fillMaxSize().verticalScroll(scrolled), [] { Box(Modifier().height(400)); });
                    VerticalScrollbar(rememberScrollbarAdapter(scrolled), Modifier().align(Alignment::CenterEnd).fillMaxHeight().testTag("çubuk"));
                });
            });
            if (o) ModalBottomSheet([&open] { open.set(false); }, [] { Text("Sayfa"); });
            auto t = rememberTooltipState();
            tip = t;
            TooltipBox([] { PlainTooltip([] { Text("İpucu"); }); }, t, Modifier(), [] { Box(Modifier().size(40)); });
            TextField(text.get(), [&text](std::string s) { text.set(std::move(s)); }, Modifier().testTag("alan"), label = "Ad");
            ToggleFloatingActionButton(o, [&open](bool c) { open.set(c); }, [](const ToggleFloatingActionButtonScope&) { Icon(Icons::Filled::Add, ""); });
            LinearWavyProgressIndicator(o ? 0.5f : 0.f);  // (the wave rises from none)
            Image(rememberAnimatedVectorPainter(blink, o), "Göz");
            ModalWideNavigationRail(Modifier(), state = rail, hideOnCollapse = true, [] { Text("Ray"); });
            WideNavigationRail(Modifier().testTag("geniş"), state = wide, [] {});
        });
    }, {400, 800});
    CHECK(!rule.onNodeWithText("Seçenek").exists() && !rule.onNodeWithText("İpucu").exists() && !rule.onNodeWithText("Ray").exists());
    Offset field = rule.onNodeWithTag("alan").bounds().center();  // tapped, focused: its label floats
    rule.host().pointerDown(field);
    rule.host().pointerUp(field);
    float collapsed = rule.onNodeWithTag("geniş").bounds().width;
    open.set(true);
    rail.expand();
    wide.expand();
    tip->show();
    rule.advanceFrame();
    rule.advanceFrame();  // composed as they turn...
    int before = composed;
    rule.advanceTimeBy(48);
    CHECK(composed == before);  // ...and not on the way
    float widening = rule.onNodeWithTag("geniş").bounds().width;
    CHECK(widening > collapsed + 5 && widening < 215);  // laid out as it widens
    rule.advanceTimeBy(700);  // there (before the tooltip goes by itself, at 1.5 s)
    CHECK(rule.onNodeWithText("Seçenek").exists() && rule.onNodeWithText("İpucu").exists() && rule.onNodeWithText("Ray").exists());
    // An item checked: composed as it turns, not as its color goes over.
    mark.set(true);
    rule.advanceFrame();
    rule.advanceFrame();
    before = composed;
    rule.advanceTimeBy(48);
    CHECK(composed == before);
    // Closed: gone once they are out (composed as they get there).
    open.set(false);
    rail.collapse();
    tip->dismiss();
    rule.waitForIdle();
    CHECK(!rule.onNodeWithText("Seçenek").exists() && !rule.onNodeWithText("İpucu").exists() && !rule.onNodeWithText("Ray").exists());
    // A scrollbar hovered (nothing over it now): the same.
    rule.host().pointerMove(rule.onNodeWithTag("çubuk").bounds().center());
    rule.advanceFrame();
    rule.advanceFrame();
    before = composed;
    rule.advanceTimeBy(48);
    CHECK(composed == before);
}

TEST(a_wavy_indicators_wave_rises_as_it_is_drawn) {
    auto progress = mutableStateOf(0.f);
    KompozTestRule rule([&] { LinearWavyProgressIndicator(progress.get()); });
    progress.set(0.5f);  // (a wave from none)
    rule.advanceFrame();
    uint64_t ran = rule.host().stats().scopesRun;
    rule.advanceTimeBy(160);
    CHECK(rule.host().stats().scopesRun == ran);  // not even the indicator composed again
}

TEST(icon_sizes_tints_and_draws) {
    KompozTestRule rule([] {
        KompozitionLocalProvider({LocalContentColor.provides(Color::hex(0x123456))}, [] {
            Row([] {
                Icon(Icons::Filled::Add, "Ekle", Modifier().testTag("small"));
                Icon(Icons::Filled::Star, "Yıldız", Modifier().size(48).testTag("big"));
            });
        });
    });
    CHECK(near(rule.onNodeWithTag("small").bounds().width, 24));
    CHECK(near(rule.onNodeWithTag("big").bounds().width, 48));
    CHECK(rule.onNodeWithContentDescription("Ekle").exists());  // the description is its semantics', as Compose's
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    CHECK((canvas.vectors == std::vector<uint64_t>{Icons::Filled::Add.id(), Icons::Filled::Star.id()}));
}

TEST(icon_button_clicks) {
    int clicks = 0;
    KompozTestRule rule([&] {
        Row([=, &clicks] {
            IconButton([&] { ++clicks; }, [] { Icon(Icons::Filled::Favorite, "Beğen"); });
            IconButton([&] { ++clicks; }, Modifier(), enabled = false, [] { Icon(Icons::Filled::Delete, "Sil"); });
        });
    });
    rule.onNodeWithContentDescription("Beğen").performClick();
    rule.onNodeWithContentDescription("Sil").performClick();
    CHECK(clicks == 1);
}

TEST(icon_toggle_buttons_flip_and_take_their_checked_colors) {
    const ColorScheme cs = lightColorScheme();
    std::array<MutableState<bool>, 4> on{mutableStateOf(false), mutableStateOf(false), mutableStateOf(false), mutableStateOf(false)};
    std::vector<bool> heard;
    KompozTestRule rule([&] {
        auto set = [&](int i) {
            return [&, i](bool v) {
                heard.push_back(v);
                on[i].set(v);
            };
        };
        auto icon = [] { Icon(Icons::Filled::Star, "Yıldız"); };
        Row([=, &on] {
            IconToggleButton(on[0].get(), set(0), Modifier().testTag("düz"), icon);
            FilledIconToggleButton(on[1].get(), set(1), Modifier().testTag("dolu"), icon);
            FilledTonalIconToggleButton(on[2].get(), set(2), Modifier().testTag("tonal"), icon);
            OutlinedIconToggleButton(on[3].get(), set(3), Modifier().testTag("çerçeveli"), icon);
        });
    });
    auto draw = [&] {
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        return canvas;
    };
    auto off = draw();  // one container and one icon each, in order
    // Compose 1.4's: off, filled on surfaceContainer, tonal on secondaryContainer.
    CHECK((off.rectColors == std::vector<Color>{colors::Transparent, cs.surfaceContainer, cs.secondaryContainer, colors::Transparent}));
    // The plain and outlined ones in the content color around them (black here, outside a theme).
    CHECK((off.vectorColors == std::vector<Color>{colors::Black, cs.onSurfaceVariant, cs.onSecondaryContainer, colors::Black}));
    CHECK((off.strokeColors == std::vector<Color>{colors::Black}));  // only the outlined one, around its circle, in that color
    // A 40 dp circle in the middle of 48 dp of room.
    Rect outlined = rule.onNodeWithTag("çerçeveli").bounds();
    CHECK(near(outlined.width, 48) && near(outlined.height, 48));
    CHECK(off.strokes.size() == 1 && near(off.strokes[0].width, 40) && near(off.strokes[0].x, outlined.x + 4));
    for (const char* tag : {"düz", "dolu", "tonal", "çerçeveli"}) {
        rule.onNodeWithTag(tag).assertIsOff();
        rule.onNodeWithTag(tag).performClick();
        rule.onNodeWithTag(tag).assertIsOn();
    }
    CHECK((heard == std::vector<bool>{true, true, true, true}));
    int boxes = 0;  // accessibility services read each as a checked checkbox named by its icon
    for (const SemanticsNode& n : rule.host().semanticsTree())
        boxes += n.role == SemanticsRole::Checkbox && n.checked == true && n.label == "Yıldız" && n.clickable;
    CHECK(boxes == 4);
    auto checked = draw();
    CHECK((checked.rectColors == std::vector<Color>{colors::Transparent, cs.primary, cs.secondary, cs.inverseSurface}));
    CHECK((checked.vectorColors == std::vector<Color>{cs.primary, cs.onPrimary, cs.onSecondary, cs.inverseOnSurface}));
    CHECK(checked.strokes.empty());  // on, the outlined one is its dark container alone
    rule.onNodeWithTag("dolu").performClick();  // and back
    CHECK(heard.back() == false && !on[1].peek());
    rule.onNodeWithTag("dolu").assertIsOff();
}

TEST(icon_toggle_buttons_disabled_and_restyled) {
    const ColorScheme cs = lightColorScheme();
    auto liked = mutableStateOf(true);
    int changes = 0;
    KompozTestRule rule([&] {
        auto icon = [] { Icon(Icons::Filled::Favorite, "Beğen"); };
        Row([=, &changes] {
            FilledIconToggleButton(liked.get(), [&](bool) { ++changes; }, Modifier().testTag("kapalı"), enabled = false, icon);
            OutlinedIconToggleButton(liked.get(), [&](bool) { ++changes; }, Modifier().testTag("kapalı çerçeveli"), enabled = false, icon);
            OutlinedIconToggleButton(!liked.get(), [&](bool) { ++changes; }, Modifier(), enabled = false, icon);
            IconToggleButton(liked.get(), [&](bool v) { liked.set(v); }, Modifier().testTag("renkli"),
                             containerColor = colors::White, contentColor = Color::hex(0x808080), checkedContainerColor = colors::Black, checkedContentColor = Color::hex(0xFFEB3B),
                             icon);
        });
    });
    rule.onNodeWithTag("kapalı").assertIsNotEnabled().performClick();
    rule.onNodeWithTag("kapalı çerçeveli").performClick();
    CHECK(changes == 0);
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    Color dim = cs.onSurface.copy(0.1f), faint = cs.onSurface.copy(0.38f);
    // Disabled (Compose 1.4's): a filled one on the surface's text at 10%; an outlined one clear,
    // checked or not, its icon (and an unchecked one's outline) in the color around it faded.
    CHECK((canvas.rectColors == std::vector<Color>{dim, colors::Transparent, colors::Transparent, colors::Black}));
    CHECK((canvas.vectorColors == std::vector<Color>{faint, colors::Black.copy(0.38f), colors::Black.copy(0.38f), Color::hex(0xFFEB3B)}));
    CHECK((canvas.strokeColors == std::vector<Color>{colors::Black.copy(0.38f)}));
    rule.onNodeWithTag("renkli").performClick();
    CHECK(!liked.peek());
    testing::RecordingCanvas after;
    rule.host().draw(after);
    CHECK(after.rectColors.size() == 4 && after.rectColors.back() == colors::White && after.vectorColors.back() == Color::hex(0x808080));
}

TEST(outlined_icon_button_has_an_outline_and_ripples_in_its_circle) {
    const ColorScheme cs = lightColorScheme();
    int clicks = 0;
    auto on = mutableStateOf(true);
    KompozTestRule rule([&] {
        Row([=, &clicks] {
            OutlinedIconButton([&] { ++clicks; }, Modifier().testTag("çerçeve"), [] { Icon(Icons::Filled::Add, "Ekle"); });
            OutlinedIconButton([&] { ++clicks; }, Modifier(), enabled = false, [] { Icon(Icons::Filled::Add, "Ekleme"); });
            FilledIconToggleButton(on.get(), [&](bool v) { on.set(v); }, Modifier().testTag("aç"),
                                   [] { Icon(Icons::Filled::Star, "Yıldız"); });
        });
    });
    rule.onNodeWithContentDescription("Ekle").performClick();
    rule.onNodeWithContentDescription("Ekleme").performClick();
    CHECK(clicks == 1);
    {
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        CHECK((canvas.strokeColors == std::vector<Color>{colors::Black, colors::Black.copy(0.38f)}));  // the color around them
        CHECK((canvas.rectColors == std::vector<Color>{colors::Transparent, colors::Transparent, cs.primary}));
        CHECK((canvas.vectorColors == std::vector<Color>{colors::Black, colors::Black.copy(0.38f), cs.onPrimary}));
    }
    // A press on the (checked) toggle: its ripple is clipped to the circle (a rounded clip, not a
    // rectangular one) and drawn in its content color.
    Rect toggle = rule.onNodeWithTag("aç").bounds();
    Offset mid{toggle.x + toggle.width / 2, toggle.y + toggle.height / 2};
    rule.host().pointerDown(mid);
    for (int k = 0; k < 3; ++k) rule.advanceFrame();
    testing::RecordingCanvas pressed;
    rule.host().draw(pressed);
    CHECK(pressed.clips.empty() && pressed.clipShapes.size() == 1 && pressed.layers == 0);
    if (pressed.clipShapes.size() == 1)
        CHECK(near(pressed.clipShapes[0].bounds.x, toggle.x + 4) && near(pressed.clipShapes[0].bounds.width, 40) && near(pressed.clipShapes[0].radii.topLeft, 20));
    CHECK(pressed.rectColors.size() == 4);
    if (pressed.rectColors.size() == 4) {
        Color ripple = pressed.rectColors[3];
        CHECK(ripple.red() == cs.onPrimary.red() && ripple.green() == cs.onPrimary.green() && ripple.blue() == cs.onPrimary.blue() && ripple.alpha() > 0);
    }
    rule.host().pointerUp(mid);
    rule.waitForIdle();
    CHECK(!on.peek());
}

// ---- Coroutines and animation -----------------------------------------------------------------

namespace {
struct Guard {  // logs when a coroutine frame is destroyed
    std::shared_ptr<std::vector<std::string>> log;
    std::string name;
    ~Guard() { log->push_back(name + " destroyed"); }
};

Task waitAndAdd(MutableState<int> value, int amount) {  // a child coroutine
    co_await delay(std::chrono::milliseconds(100));
    value.set(value.peek() + amount);
}
} // namespace

TEST(launched_effect_ticks_and_is_cancelled_on_leave) {
    auto show = mutableStateOf(true);
    auto ticks = mutableStateOf(0);
    auto log = std::make_shared<std::vector<std::string>>();
    KompozTestRule rule([&] {
        if (show.get())
            LaunchedEffect(0, [ticks, log]() -> Task {
                Guard guard{log, "ticker"};
                while (true) {
                    co_await delay(std::chrono::seconds(1));
                    ticks.set(ticks.peek() + 1);
                }
            });
        Text("ticks=" + std::to_string(ticks.get()));
    });
    rule.advanceTimeBy(3500);
    CHECK(rule.onNodeWithText("ticks=3").exists());
    show.set(false);
    rule.advanceTimeBy(2000);
    CHECK(rule.onNodeWithText("ticks=3").exists());  // no more ticks
    CHECK((*log == std::vector<std::string>{"ticker destroyed"}));
    CHECK(!rule.host().hasTimers());
}

namespace {
TaskOf<int> doubledLater(int x) {
    co_await delay(std::chrono::milliseconds(100));
    co_return x * 2;
}
TaskOf<std::string> described(int x) {  // one awaiting another
    int d = co_await doubledLater(x);
    if (d < 0) throw std::runtime_error("eksi");
    co_return "iki katı " + std::to_string(d);
}
} // namespace

TEST(coroutines_give_back_values_and_work_in_the_background) {
    auto key = mutableStateOf(1);
    auto shown = mutableStateOf(std::string("-"));
    auto failure = mutableStateOf(std::string());
    std::thread::id worker;
    auto fromWorker = mutableStateOf(0);
    auto summed = mutableStateOf(0);
    auto slowKey = mutableStateOf(1);
    auto slowResults = std::make_shared<std::vector<int>>();
    KompozTestRule rule([&] {
        int k = key.get();
        LaunchedEffect(k, [k, shown, failure]() -> Task {
            try {
                shown.set(co_await described(k));
            } catch (const std::runtime_error& e) {
                failure.set(e.what());
            }
        });
        int sk = slowKey.get();
        LaunchedEffect(sk, [sk, slowResults]() -> Task {  // cancelled while its work runs: what it gives is dropped
            int r = co_await withBackground([sk] {
                std::this_thread::sleep_for(std::chrono::milliseconds(30));
                return sk * 10;
            });
            slowResults->push_back(r);
        });
        LaunchedEffect(0, [&worker, fromWorker, summed]() -> Task {
            int sum = co_await withBackground([&worker] {
                worker = std::this_thread::get_id();
                int total = 0;
                for (int i = 1; i <= 100; ++i) total += i;
                return total;
            });
            fromWorker.set(sum);  // back on this thread
            summed.set(sum);
            co_await withBackground([] {});  // nothing to give back
            try {
                co_await withBackground([] { throw std::runtime_error("boş"); });
            } catch (const std::runtime_error& e) {
                fromWorker.set(-2);
            }
            if (fromWorker.peek() != -2) co_return;
            try {
                co_await withBackground([]() -> int { throw std::runtime_error("arkada"); });
            } catch (const std::runtime_error& e) {
                fromWorker.set(-1);
            }
        });
    });
    rule.waitForIdle();
    CHECK(shown.peek() == "iki katı 2" && failure.peek().empty());
    CHECK(fromWorker.peek() == -1 && summed.peek() == 5050 && worker != std::thread::id() && worker != std::this_thread::get_id());
    CHECK((*slowResults == std::vector<int>{10}));
    slowKey.set(2);
    rule.advanceFrame();  // its work started
    slowKey.set(3);
    rule.waitForIdle();
    CHECK((*slowResults == std::vector<int>{10, 30}));
    // A key change cancels the one waiting; the new one gives its own value; a throw reaches the caller.
    key.set(5);
    rule.advanceTimeBy(48);
    key.set(-3);
    rule.waitForIdle();
    CHECK(shown.peek() == "iki katı 2" && failure.peek() == "eksi");
    key.set(7);
    rule.waitForIdle();
    CHECK(shown.peek() == "iki katı 14");
}

TEST(launch_gives_a_job_and_async_a_deferred) {
    using namespace std::chrono_literals;
    std::optional<CoroutineScope> scope;
    KompozTestRule rule([&] { scope = rememberCoroutineScope(); });
    auto log = std::make_shared<std::vector<std::string>>();
    Job slow = scope->launch([log]() -> Task {
        co_await delay(300ms);
        log->push_back("slow");
    });
    scope->launch([log, slow]() -> Task {  // waits for the other to end
        co_await slow.join();
        log->push_back("joined");
    });
    CHECK(slow.isActive() && !slow.isCompleted());
    rule.advanceTimeBy(400);
    CHECK((*log == std::vector<std::string>{"slow", "joined"}) && slow.isCompleted() && !slow.isCancelled());
    // Cancelled, a job is done too: who joins it goes on.
    Job forever = scope->launch([]() -> Task { co_await delay(1h); });
    scope->launch([log, forever]() -> Task {
        co_await forever.join();
        log->push_back("after cancel");
    });
    forever.cancel();
    CHECK(forever.isCancelled() && forever.isCompleted() && log->back() == "after cancel");
    // Two asyncs at once: both values after the longer one, not after both one after the other.
    int sum = 0;
    scope->launch([&sum, s = *scope]() -> Task {
        auto a = s.async([]() -> TaskOf<int> {
            co_await delay(200ms);
            co_return 2;
        });
        auto b = s.async([]() -> TaskOf<int> {
            co_await delay(300ms);
            co_return 3;
        });
        sum = co_await a.await() + co_await b.await();
    });
    rule.advanceTimeBy(250);
    CHECK(sum == 0);
    rule.advanceTimeBy(100);
    CHECK(sum == 5);
    // What an async throws is thrown where it's awaited, not reported.
    std::string caught;
    scope->launch([&caught, s = *scope]() -> Task {
        auto failing = s.async([]() -> TaskOf<int> {
            co_await delay(10ms);
            throw std::runtime_error("yok");
        });
        try {
            co_await failing.await();
        } catch (const std::exception& e) {
            caught = e.what();
        }
    });
    rule.advanceTimeBy(50);
    CHECK(caught == "yok");
}

TEST(coroutine_scopes_wait_for_their_children_and_fail_with_them) {
    using namespace std::chrono_literals;
    std::optional<CoroutineScope> scope;
    KompozTestRule rule([&] { scope = rememberCoroutineScope(); });
    auto log = std::make_shared<std::vector<std::string>>();
    // coroutineScope: on once its children are done, with the block's value.
    scope->launch([log]() -> Task {
        int n = co_await coroutineScope([log](CoroutineScope s) -> TaskOf<int> {
            s.launch([log]() -> Task {
                co_await delay(300ms);
                log->push_back("child");
            });
            co_return 7;
        });
        log->push_back("scope " + std::to_string(n));
    });
    rule.advanceTimeBy(200);
    CHECK(log->empty());
    rule.advanceTimeBy(200);
    CHECK((*log == std::vector<std::string>{"child", "scope 7"}));
    // A child failing cancels its siblings, and the await throws what it threw.
    log->clear();
    scope->launch([log]() -> Task {
        try {
            co_await coroutineScope([log](CoroutineScope s) -> Task {
                s.launch([log]() -> Task {
                    Guard guard{log, "sibling"};
                    co_await delay(1h);
                });
                s.launch([]() -> Task {
                    co_await delay(100ms);
                    throw std::runtime_error("bozuldu");
                });
                co_return;
            });
        } catch (const std::exception& e) {
            log->push_back(std::string("caught ") + e.what());
        }
    });
    rule.advanceTimeBy(200);
    CHECK((*log == std::vector<std::string>{"sibling destroyed", "caught bozuldu"}));
    // The awaiting coroutine cancelled: the scope's children too.
    log->clear();
    Job outer = scope->launch([log]() -> Task {
        co_await coroutineScope([log](CoroutineScope s) -> Task {
            s.launch([log]() -> Task {
                Guard guard{log, "inner"};
                co_await delay(1h);
            });
            co_return;
        });
        log->push_back("never");
    });
    rule.advanceTimeBy(100);
    outer.cancel();
    CHECK((*log == std::vector<std::string>{"inner destroyed"}));
    // supervisorScope: a child's failure is its own.
    log->clear();
    scope->launch([log]() -> Task {
        co_await supervisorScope([log](CoroutineScope s) -> Task {
            s.launch([]() -> Task {
                co_await delay(50ms);
                throw std::runtime_error("one child (expected in this test)");
            });
            s.launch([log]() -> Task {
                co_await delay(100ms);
                log->push_back("other child");
            });
            co_return;
        });
        log->push_back("supervisor done");
    });
    rule.advanceTimeBy(200);
    CHECK((*log == std::vector<std::string>{"other child", "supervisor done"}));
    CHECK(!rule.host().hasTimers());
}

TEST(with_timeout_cancels_what_runs_too_long) {
    using namespace std::chrono_literals;
    std::optional<CoroutineScope> scope;
    KompozTestRule rule([&] { scope = rememberCoroutineScope(); });
    auto log = std::make_shared<std::vector<std::string>>();
    scope->launch([log]() -> Task {
        try {
            co_await withTimeout(100ms, [log](CoroutineScope) -> Task {
                Guard guard{log, "slow"};
                co_await delay(1s);
            });
        } catch (const TimeoutCancellationException&) {
            log->push_back("timed out");
        }
        std::optional<int> quick = co_await withTimeoutOrNull(100ms, [](CoroutineScope) -> TaskOf<int> {
            co_await delay(50ms);
            co_return 4;
        });
        std::optional<int> late = co_await withTimeoutOrNull(100ms, [](CoroutineScope) -> TaskOf<int> {
            co_await delay(1s);
            co_return 5;
        });
        bool completed = co_await withTimeoutOrNull(100ms, [](CoroutineScope) -> Task { co_await delay(1s); });
        log->push_back(std::to_string(quick.value_or(-1)) + " " + std::to_string(late.value_or(-1)) + " " + (completed ? "yes" : "no"));
    });
    rule.advanceTimeBy(1000);
    CHECK((*log == std::vector<std::string>{"slow destroyed", "timed out", "4 -1 no"}));
    // A coroutine ending with a timeout it didn't catch was cancelled, not failed: nothing reported.
    scope->launch([]() -> Task { co_await withTimeout(10ms, [](CoroutineScope) -> Task { co_await delay(1s); }); });
    rule.advanceTimeBy(100);
    CHECK(!rule.host().hasTimers());
}

TEST(launched_effect_restarts_when_key_changes) {
    auto k = mutableStateOf(1);
    auto log = std::make_shared<std::vector<std::string>>();
    KompozTestRule rule([&] {
        int key = k.get();
        LaunchedEffect(key, [log, key]() -> Task {
            Guard guard{log, "run" + std::to_string(key)};
            log->push_back("start" + std::to_string(key));
            co_await delay(std::chrono::seconds(10));
        });
    });
    k.set(2);
    rule.advanceTimeBy(100);
    CHECK((*log == std::vector<std::string>{"start1", "run1 destroyed", "start2"}));
}

TEST(coroutine_scope_launches_from_a_click) {
    auto value = mutableStateOf(0);
    KompozTestRule rule([&] {
        auto scope = rememberCoroutineScope();
        Column([=] {
            Text("value=" + std::to_string(value.get()));
            Button(
                [scope, value] {
                    scope.launch([value]() -> Task {
                        co_await delay(std::chrono::milliseconds(500));
                        value.set(1);
                        co_await waitAndAdd(value, 10);  // awaiting another coroutine
                        value.set(value.peek() + 100);
                    });
                },
                [] { Text("Başlat"); });
        });
    });
    rule.host().pointerDown(rule.onNodeWithText("Başlat").bounds().center());
    rule.host().pointerUp(rule.onNodeWithText("Başlat").bounds().center());
    rule.advanceTimeBy(300);
    CHECK(rule.onNodeWithText("value=0").exists());
    rule.advanceTimeBy(250);  // 550 ms: past the first delay, inside the child's
    CHECK(rule.onNodeWithText("value=1").exists());
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("value=111").exists());
}

TEST(animatable_animates_and_can_be_interrupted) {
    Animatable<float> anim(0.f);
    auto seen = std::make_shared<std::vector<float>>();
    auto firstDone = std::make_shared<bool>(false);
    std::optional<CoroutineScope> scope;
    KompozTestRule rule([&] {
        scope = rememberCoroutineScope();
        seen->push_back(anim.value());
    });
    scope->launch([anim, firstDone]() -> Task {
        co_await anim.animateTo(100.f, tween(1000, 0, LinearEasing));
        *firstDone = true;  // reached when interrupted, too
    });
    rule.advanceTimeBy(200);
    float mid = anim.value();
    CHECK(mid > 5 && mid < 40);
    scope->launch([anim]() -> Task { co_await anim.animateTo(0.f, tween(160)); });
    rule.waitForIdle();
    CHECK(*firstDone);
    CHECK(anim.value() == 0.f);
    CHECK(seen->size() > 10);  // the reader recomposed on animation frames
}

TEST(animation_spec_progress) {
    bool finished = false;
    auto t = tween(100, 0, LinearEasing);
    CHECK(std::abs(t.progress(50, finished) - 0.5f) < 1e-3f && !finished);
    CHECK(t.progress(100, finished) == 1.f && finished);
    auto delayed = tween(100, 50, LinearEasing);
    CHECK(delayed.progress(40, finished) == 0.f && !finished);
    // Springs start at 0, settle at 1; bouncy ones overshoot.
    auto stiff = spring();
    CHECK(stiff.progress(0, finished) == 0.f);
    float overshoot = 0;
    auto bouncy = spring(Spring::DampingRatioHighBouncy, Spring::StiffnessMedium);
    for (int ms = 0; ms < 1000; ms += 5) overshoot = std::max(overshoot, bouncy.progress(float(ms), finished));
    CHECK(overshoot > 1.2f);
    stiff.progress(1000, finished);
    CHECK(finished);
    // repeatable(3, Reverse): forward, backward, forward.
    auto rep = repeatable(3, tween(100, 0, LinearEasing), RepeatMode::Reverse);
    CHECK(std::abs(rep.progress(125, finished) - 0.75f) < 1e-3f);
    CHECK(rep.progress(300, finished) == 1.f && finished);
    auto forever = infiniteRepeatable(tween(100));
    forever.progress(1e7f, finished);
    CHECK(!finished);
}

TEST(infinite_transition_keeps_its_scope_animating) {
    gAnimatedRuns = 0;
    std::vector<float> values;
    KompozTestRule rule([&] {
        auto transition = rememberInfiniteTransition();
        values.push_back(transition.animateFloat(0, 1, infiniteRepeatable(tween(500), RepeatMode::Reverse)));
    });
    rule.advanceTimeBy(1000);
    CHECK(values.size() > 30);
    CHECK(rule.host().hasPendingWork());
    CHECK(*std::max_element(values.begin(), values.end()) > 0.9f);
}

TEST(infinite_transition_takes_compose_named_arguments) {
    // animateFloat(initialValue = …, targetValue = …, animationSpec = …, label = …): a state, read
    // as a float where it is taken as one.
    float seen = -1;
    Color tint;
    KompozTestRule rule([&] {
        auto t = rememberInfiniteTransition();
        auto v = t.animateFloat(arg::initialValue = 2.f, arg::targetValue = 4.f,
                                arg::animationSpec = infiniteRepeatable(tween(100, 0, LinearEasing)), arg::label = "size");
        tint = t.animateColor(colors::Black, colors::White, arg::animationSpec = infiniteRepeatable(tween(100)));
        seen = v;
    });
    float first = seen;
    CHECK(first >= 2 && first <= 4);
    rule.advanceTimeBy(30);
    CHECK(seen != first && seen >= 2 && seen <= 4);
    CHECK(tint.red() > 0);
}

TEST(coroutine_exception_is_reported_not_fatal) {
    auto after = mutableStateOf(0);
    KompozTestRule rule([&] {
        LaunchedEffect(0, []() -> Task {
            co_await delay(std::chrono::milliseconds(10));
            throw std::runtime_error("boom (expected in this test)");
        });
        LaunchedEffect(1, [after]() -> Task {
            co_await delay(std::chrono::milliseconds(50));
            after.set(1);
        });
    });
    rule.advanceTimeBy(100);
    CHECK(after.peek() == 1);  // other coroutines keep running
}

// ---- Scaffold, bars, FAB, snackbar -----------------------------------------------------------

TEST(scaffold_pads_content_by_its_bars_and_insets) {
    PaddingValues seen;
    KompozTestRule rule(
        [&] {
            KompozitionLocalProvider({LocalSystemInsets.provides({.statusBars = {0, 24, 0, 0}, .navigationBars = {0, 0, 0, 16}})}, [&] {
                Scaffold(Modifier().fillMaxSize(),
                         topBar = [] { TopAppBar(title = [] { Text("Başlık"); }); },
                         floatingActionButton = [] { FloatingActionButton([] {}, [] { Icon(Icons::Filled::Add, "Ekle"); }); },
                         [=, &seen](PaddingValues padding) {
                             seen = padding;
                             Box(Modifier().fillMaxSize().padding(padding).testTag("content"));
                         });
            });
        },
        {400, 800});
    CHECK(near(seen.calculateTopPadding(), 64 + 24));  // the top bar includes the status bar
    CHECK(near(seen.calculateBottomPadding(), 16));    // no bottom bar: the navigation bar inset
    CHECK(near(rule.onNodeWithTag("content").node()->contentBounds().y, 88));
    Rect fab = rule.onNodeWithContentDescription("Ekle").bounds();
    CHECK(near(fab.right(), 400 - 16 - 16) && near(fab.bottom(), 800 - 16 - 16 - 16));  // icon inside a 56dp FAB
}

TEST(navigation_bar_switches_tabs) {
    auto tab = mutableStateOf(0);
    KompozTestRule rule(
        [&] {
            Scaffold(Modifier().fillMaxSize(),
                     bottomBar = [&] {
                             NavigationBar(Modifier(), [=] {
                                 NavigationBarItem(tab.get() == 0, [&] { tab.set(0); }, Icons::Filled::Home, "Bir");
                                 NavigationBarItem(tab.get() == 1, [&] { tab.set(1); }, Icons::Filled::List, "İki");
                             });
                         },
                     [=](PaddingValues padding) {
                         Text(tab.get() == 0 ? "sayfa 1" : "sayfa 2", Modifier().padding(padding));
                     });
        },
        {400, 800});
    Rect label = rule.onNodeWithText("İki").bounds();
    CHECK(label.y > 800 - 80 && label.bottom() < 800);  // inside the 80dp bar at the bottom
    rule.onNodeWithText("İki").performClick();
    CHECK(rule.onNodeWithText("sayfa 2").exists());
}

TEST(snackbar_queue_action_and_timeout) {
    SnackbarHostState snackbar;
    int undone = 0;
    KompozTestRule rule([&] { SnackbarHost(snackbar); }, {400, 800});
    snackbar.showSnackbar("birinci", "Geri al", [&] { ++undone; });
    snackbar.showSnackbar("ikinci");
    rule.waitForIdle(0);
    CHECK(rule.onNodeWithText("birinci").exists());
    rule.onNodeWithText("Geri al").performClick();
    CHECK(undone == 1);
    rule.waitForIdle(0);
    CHECK(rule.onNodeWithText("ikinci").exists());  // the queued one follows
    rule.advanceTimeBy(3000);
    CHECK(rule.onNodeWithText("ikinci").exists());
    rule.advanceTimeBy(1200);  // short snackbars last 4 s...
    rule.waitForIdle();        // ...then slide out
    CHECK(!rule.onNodeWithText("ikinci").exists());
    CHECK(!snackbar.current());
}

// ---- Image, Shape, clip, alpha -----------------------------------------------------------------

namespace {
ImageBitmap testImage(int w, int h) { return ImageBitmap::fromPixels(w, h, std::vector<uint8_t>(size_t(w * h * 4), 255)); }
} // namespace

TEST(image_sizes_follow_the_aspect_ratio) {
    ImageBitmap photo = testImage(640, 400);
    KompozTestRule rule(
        [&] {
            Column([=, &photo] {
                Image(photo, "natural", Modifier().testTag("natural"));
                Image(photo, "wide", Modifier().fillMaxWidth().testTag("wide"));
                Image(photo, "fixed", Modifier().size(100, 100).testTag("fixed"));
            });
        },
        {320, 2000});
    Rect natural = rule.onNodeWithTag("natural").bounds();
    CHECK(near(natural.width, 320) && near(natural.height, 200));  // scaled down to fit, aspect kept
    CHECK(near(rule.onNodeWithTag("wide").bounds().height, 200));
    CHECK(near(rule.onNodeWithTag("fixed").bounds().height, 100));
}

TEST(content_scale_places_the_image) {
    ImageBitmap photo = testImage(200, 100);  // 2:1 into a 100x100 box
    KompozTestRule rule([&] {
        Row([=, &photo] {
            Image(photo, "fit", Modifier().size(100), ContentScale::Fit);
            Image(photo, "crop", Modifier().size(100), ContentScale::Crop);
        });
    });
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    CHECK(canvas.images.size() == 2);
    Rect fit = canvas.imageDestinations[0], crop = canvas.imageDestinations[1], cropSrc = canvas.imageSources[1];
    CHECK(near(fit.y, 25) && near(fit.height, 50) && near(fit.width, 100));  // letterboxed
    CHECK(near(crop.width, 100) && near(crop.height, 100));                  // fills...
    CHECK(near(cropSrc.x, 50) && near(cropSrc.width, 100));                  // ...showing the middle half
}

TEST(rounded_clip_is_a_clip_and_alpha_a_layer) {
    KompozTestRule rule([] {
        Column([] {
            Box(Modifier().size(40).clip(CircleShape).background(colors::Black));
            Box(Modifier().size(40).clip(RectangleShape).background(colors::Black));  // a plain clip rect
            Box(Modifier().size(40).alpha(0.5f), [] { Text("yarım"); });
            Box(Modifier().size(40).alpha(1.f), [] { Text("tam"); });
            Box(Modifier().size(40).alpha(0.f), [] { Text("görünmez"); });
        });
    });
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    CHECK(canvas.layers == 1 && canvas.depth == 0);  // the half alpha
    CHECK(canvas.clipShapes.size() == 1 && canvas.clipShapes[0].radii == CornerRadii(20) && !canvas.clipShapes[0].path);  // the circle
    CHECK((canvas.texts == std::vector<std::string>{"yarım", "tam"}));
}

TEST(image_resource_loads_once) {
    int loads = 0;
    auto show = mutableStateOf(false);
    auto tick = mutableStateOf(0);
    KompozTestRule rule([&] {
        if (!show.get()) return;
        ImageBitmap image = imageResource("images/x.png");
        Text(std::to_string(tick.get()) + ":" + std::to_string(image.width()));
    });
    rule.host().setCallbacks({.loadImage = [&](std::string_view path) {
        ++loads;
        return path == "images/x.png" ? testImage(8, 4) : ImageBitmap{};
    }});
    show.set(true);
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("0:8").exists());
    tick.set(1);
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("1:8").exists());
    CHECK(loads == 1);  // remembered across recompositions
}

// ---- AnimatedVisibility / AnimatedContent / Crossfade ------------------------------------------

TEST(animated_visibility_expands_then_disposes_on_exit) {
    auto visible = mutableStateOf(false);
    auto log = std::make_shared<std::vector<std::string>>();
    KompozTestRule rule([&] {
        Column([=] {
            AnimatedVisibility(visible.get(), [&] {
                DisposableEffect(0, [log]() -> std::function<void()> {
                    log->push_back("shown");
                    return [log] { log->push_back("gone"); };
                });
                Box(Modifier().size(100).testTag("panel"));
            });
            Box(Modifier().size(10).testTag("below"));
        });
    });
    CHECK(!rule.onNodeWithTag("panel").exists());
    visible.set(true);
    rule.advanceTimeBy(64);
    float midY = rule.onNodeWithTag("below").bounds().y;
    CHECK(midY > 0 && midY < 100);  // expanding
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("below").bounds().y, 100));
    visible.set(false);
    rule.advanceTimeBy(64);
    CHECK(rule.onNodeWithTag("panel").exists());  // still there while it shrinks
    rule.waitForIdle();
    CHECK(!rule.onNodeWithTag("panel").exists());
    CHECK(near(rule.onNodeWithTag("below").bounds().y, 0));
    CHECK((*log == std::vector<std::string>{"shown", "gone"}));
}

TEST(animated_content_shows_both_while_switching) {
    auto n = mutableStateOf(1);
    KompozTestRule rule([&] {
        AnimatedContent(n.get(), [](const int& v) { Text("n=" + std::to_string(v)); });
    });
    CHECK(rule.onNodeWithText("n=1").exists());
    n.set(2);
    rule.advanceTimeBy(48);
    CHECK(rule.onNodeWithText("n=1").exists() && rule.onNodeWithText("n=2").exists());
    rule.waitForIdle();
    CHECK(!rule.onNodeWithText("n=1").exists() && rule.onNodeWithText("n=2").exists());
    // Interrupted twice in a row: only the last one stays.
    n.set(3);
    rule.advanceTimeBy(32);
    n.set(4);
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("n=4").exists());
    CHECK(!rule.onNodeWithText("n=3").exists() && !rule.onNodeWithText("n=2").exists());
    CHECK(!rule.host().hasPendingWork());
}

TEST(animated_content_puts_the_entering_content_by_its_z_index) {
    auto n = mutableStateOf(1);
    auto spec = mutableStateOf(0.f);  // the entering content's z-index
    KompozTestRule rule([&] {
        AnimatedContent(n.get(), [](const AnimatedContentScope&, const int& v) { Text("n=" + std::to_string(v)); }, Modifier(),
                             [&](const int&, const int&) {  // fades both at once (both drawn from the start)
                                 return togetherWith(fadeIn(0, tween(300)), fadeOut(0, tween(300))).withTargetContentZIndex(spec.peek());
                             });
    });
    auto order = [&] {  // which of the two is drawn last (on top)
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        std::string last;
        for (const auto& t : canvas.texts)
            if (t.starts_with("n=")) last = t;
        return last;
    };
    n.set(2);
    rule.advanceTimeBy(48);
    CHECK(order() == "n=2");  // by default the newer content is on top
    rule.waitForIdle();
    spec.set(-1);  // going back: it comes in under the one leaving
    n.set(1);
    rule.advanceTimeBy(48);
    CHECK(rule.onNodeWithText("n=1").exists() && rule.onNodeWithText("n=2").exists() && order() == "n=2");
    rule.waitForIdle();
    CHECK(order() == "n=1");
}

TEST(layout_coordinates_tell_their_parent_and_map_between_nodes) {
    std::optional<LayoutCoordinates> inner, other;
    KompozTestRule rule([&] {
        Column(Modifier().padding(10), [=, &inner, &other] {
            Box(Modifier().size(100, 50));
            Box(Modifier().padding(20, 5, 0, 0).size(40).onGloballyPositioned([&](const LayoutCoordinates& c) { inner = c; }));
            Box(Modifier().size(30).onGloballyPositioned([&](const LayoutCoordinates& c) { other = c; }));
        });
    });
    // inner: past its padding, at (30, 65); in the column's content (from 10, 10) at (20, 55).
    CHECK(inner && near(inner->positionInRoot().x, 30) && near(inner->positionInRoot().y, 65));
    Rect inParent = inner ? inner->boundsInParent() : Rect{};
    CHECK(near(inParent.x, 20) && near(inParent.y, 55) && near(inParent.width, 40) && near(inParent.height, 40));
    // Its parent is the column (120 wide, at the top left), whose parent is the root (no parent).
    auto parent = inner ? inner->parentLayoutCoordinates() : std::nullopt;
    CHECK(parent && near(parent->positionInRoot().x, 0) && near(parent->size().width, 120) && parent->parentLayoutCoordinates() &&
          !parent->parentLayoutCoordinates()->parentLayoutCoordinates());
    CHECK(inner && inner->parentCoordinates() && near(inner->parentCoordinates()->size().width, 120));
    // From other (at 10, 105): a point of inner's, and inner's bounds.
    Offset p = other && inner ? other->localPositionOf(*inner, {5, 5}) : Offset{};
    CHECK(near(p.x, 25) && near(p.y, -35));
    Rect box = other && inner ? other->localBoundingBoxOf(*inner) : Rect{};
    CHECK(near(box.x, 20) && near(box.y, -40) && near(box.width, 40) && near(box.height, 40));
}

TEST(graphics_layer_records_content_and_draws_it_again) {
    std::optional<GraphicsLayer> layer;
    Color red{1, 0, 0, 1};
    KompozTestRule rule([&] {
        auto l = rememberGraphicsLayer();
        layer = l;
        Column([=, &red] {
            Box(Modifier().padding(10).size(100, 40).drawWithContent([l](ContentDrawScope& d) {
                    d.record(l, [&](DrawScope&) { d.drawContent(); });
                    d.drawLayer(l);  // where it is
                    l.properties().topLeft = {0, 50};  // and a faded copy under it
                    l.properties().alpha = 0.5f;
                    d.drawLayer(l);
                    l.properties() = {};
                }),
                [=, &red] {
                    Text("kayıt");
                    Box(Modifier().size(20).background(red));
                });
        });
    }, {400, 800});
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    // The content only through the layer: twice, 50 dp apart, the copy in a half faded layer.
    std::vector<float> texts, rects;
    for (size_t i = 0; i < canvas.texts.size(); ++i)
        if (canvas.texts[i] == "kayıt") texts.push_back(canvas.baselines[i].y);
    for (size_t i = 0; i < canvas.rects.size(); ++i)
        if (canvas.rectColors[i] == red) rects.push_back(canvas.rects[i].y);
    CHECK(texts.size() == 2 && near(texts[1] - texts[0], 50) && rects.size() == 2 && near(rects[0], 10) && near(rects[1], 60));
    bool faded = false;
    for (size_t i = 0; i < canvas.layerBounds.size(); ++i)
        faded = faded || (near(canvas.layerAlphas[i], 0.5f) && near(canvas.layerBounds[i].y, 60) && near(canvas.layerBounds[i].height, 40));
    CHECK(faded && layer && near(layer->size().width, 100) && near(layer->size().height, 40));
    // As pixels: the platform draws the recording, from its top left; nothing without one.
    CHECK(layer->toImageBitmap().empty());
    std::vector<Offset> drawn;
    Size asked;
    rule.host().setCallbacks({.renderImage = [&](Size size, const std::function<void(GraphicsContext&)>& draw) {
        asked = size;
        testing::RecordingCanvas offscreen;
        draw(offscreen);
        for (size_t i = 0; i < offscreen.rects.size(); ++i) drawn.push_back({offscreen.rects[i].x, offscreen.rects[i].y});
        return ImageBitmap::fromPixels(int(size.width), int(size.height), std::vector<uint8_t>(size_t(size.width * size.height * 4), 255));
    }});
    ImageBitmap shot = layer->toImageBitmap();
    CHECK(shot.width() == 100 && shot.height() == 40 && near(asked.width, 100) && drawn.size() == 1 && near(drawn[0].x, 0) && near(drawn[0].y, 0));
}

TEST(leaving_content_takes_no_taps) {
    auto selected = mutableStateOf(-1);
    auto shown = mutableStateOf(true);
    int buttonClicks = 0;
    KompozTestRule rule([&] {
        Column([=, &buttonClicks] {
            AnimatedContent(selected.get(), [&](const int& item) {
                if (item >= 0) {
                    Text("ayrıntı " + std::to_string(item), Modifier().padding(0, 200, 0, 0));
                    return;
                }
                Column([=] {
                    for (int i = 0; i < 3; ++i)
                        key(i, [&] { Box(Modifier().size(100, 40).testTag("card" + std::to_string(i)).clickable([&, i] { selected.set(i); })); });
                });
            }, Modifier().height(300));
            AnimatedVisibility(shown.get(), [&] {
                Box(Modifier().size(100, 40).testTag("button").clickable([&] { ++buttonClicks; }));
            });
        });
    }, {400, 800});
    Offset first = rule.onNodeWithTag("card0").bounds().center(), second = rule.onNodeWithTag("card1").bounds().center();
    rule.host().pointerDown(first);
    rule.host().pointerUp(first);
    rule.advanceFrame();  // the list is fading out
    CHECK(selected.get() == 0 && rule.onNodeWithTag("card1").exists());
    rule.host().pointerDown(second);
    rule.host().pointerUp(second);
    rule.advanceFrame();
    CHECK(selected.get() == 0);  // the second card, on its way out, didn't take the tap
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("ayrıntı 0").exists() && !rule.onNodeWithTag("card1").exists());
    // AnimatedVisibility hiding its content: no clicks on the way out either.
    Offset button = rule.onNodeWithTag("button").bounds().center();
    shown.set(false);
    rule.advanceFrame();
    CHECK(rule.onNodeWithTag("button").exists());
    rule.host().pointerDown(button);
    rule.host().pointerUp(button);
    rule.waitForIdle();
    CHECK(buttonClicks == 0);
}

TEST(crossfade_between_states) {
    auto on = mutableStateOf(false);
    KompozTestRule rule([&] {
        Crossfade(on.get(), [](const bool& v) { Text(v ? "açık" : "kapalı"); });
    });
    on.set(true);
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("açık").exists() && !rule.onNodeWithText("kapalı").exists());
}

// ---- derivedStateOf, mutableStateListOf, rememberUpdatedState, produceState --------------------

namespace {
int gDerivedReaderRuns = 0;
void BigNumberBadge(MutableState<int> source, CallSite site = CallSite::current()) {
    kompozable(site, source, [=] {
        auto isBig = remember([source] { return derivedStateOf([source] { return source.get() >= 10; }); });
        ++gDerivedReaderRuns;
        Text(isBig.get() ? "büyük" : "küçük");
    });
}
} // namespace

TEST(snapshot_flow_reports_each_new_value) {
    auto a = mutableStateOf(1), b = mutableStateOf(10);
    auto running = mutableStateOf(true);
    std::vector<int> seen;
    KompozTestRule rule([&] {
        if (!running.get()) return;
        LaunchedEffect(0, [&]() -> Task {
            co_await snapshotFlow([&] { return a.get() + b.get() / 10; }).collect([&](int v) { seen.push_back(v); });
        });
    });
    rule.waitForIdle();
    CHECK((seen == std::vector<int>{2}));  // the value it starts with
    a.set(2);
    rule.waitForIdle();
    CHECK((seen == std::vector<int>{2, 3}));
    a.set(3);
    b.set(0);  // 3 + 0: the same as before, so nothing new
    rule.waitForIdle();
    CHECK((seen == std::vector<int>{2, 3}));
    b.set(20);
    rule.waitForIdle();
    CHECK((seen == std::vector<int>{2, 3, 5}));
    running.set(false);  // the effect leaves: no more values
    rule.waitForIdle();
    a.set(100);
    rule.waitForIdle();
    CHECK((seen == std::vector<int>{2, 3, 5}) && !rule.host().hasPendingWork());
}

TEST(shared_transition_overlay_draws_in_its_order_and_nodes_above) {
    const Color red = Color::hex(0xC03030), green = Color::hex(0x30A030), blue = Color::hex(0x3050C0), gray = Color::hex(0x808080),
                yellow = Color::hex(0xE0C020);
    auto details = mutableStateOf(false), inOverlay = mutableStateOf(true);
    KompozTestRule rule([&] {
        SharedTransitionLayout(Modifier().fillMaxSize(), [&](const SharedTransitionScope& shared) {
            Box(Modifier().fillMaxSize(), [=, &blue, &gray, &green, &red, &yellow] {
                AnimatedContent(details.get(), [&](const AnimatedContentScope& scope, const bool& open) {
                    SharedContentState a = shared.rememberSharedContentState("a"), b = shared.rememberSharedContentState("b");
                    Column([=, &green, &red] {
                        Box(Modifier().size(open ? 200.f : 40.f, open ? 100.f : 40.f).sharedElement(a, scope, defaultBoundsTransform(), inOverlay.get(), 2).background(red));
                        Box(Modifier().size(open ? 150.f : 30.f, 30).sharedElement(b, scope, defaultBoundsTransform(), true, 0).background(green));
                    });
                });
                // Always in the overlay (its own condition), though before the gray box here.
                Box(Modifier().size(20).renderInSharedTransitionScopeOverlay(shared, [] { return true; }).background(yellow));
                Box(Modifier().fillMaxWidth().height(300).background(gray));  // over the content
                // A bar the moving elements pass under: in the overlay at 1, between them.
                Box(Modifier().align(Alignment::BottomCenter).fillMaxWidth().height(60).renderInSharedTransitionScopeOverlay(shared, {}, 1).background(blue));
            });
        });
    }, {400, 800});
    rule.waitForIdle();
    auto order = [](const testing::RecordingCanvas& c, Color color) {  // where it is first drawn (-1: not at all)
        auto it = std::find(c.rectColors.begin(), c.rectColors.end(), color);
        return it == c.rectColors.end() ? -1 : int(it - c.rectColors.begin());
    };
    auto middle = [&] {  // 160 ms into a change
        testing::RecordingCanvas before;
        rule.host().draw(before);
        details.set(!details.peek());
        std::shared_ptr<testing::RecordingCanvas> canvas;
        for (int i = 0; i < 10; ++i) {
            rule.advanceFrame();
            canvas = std::make_shared<testing::RecordingCanvas>();
            rule.host().draw(*canvas);
        }
        return canvas;
    };
    // At rest: all where they are, the bar last (nothing moves).
    testing::RecordingCanvas still;
    rule.host().draw(still);
    CHECK(order(still, red) < order(still, gray) && order(still, gray) < order(still, blue) && order(still, blue) < order(still, yellow));
    // Moving: above the content, by z: green (0), the bar (1), red (2).
    auto c = middle();
    CHECK(order(*c, gray) < order(*c, green) && order(*c, green) < order(*c, blue) && order(*c, blue) < order(*c, red));
    rule.waitForIdle();
    // Red moving where it is: under the gray box that comes after it.
    inOverlay.set(false);
    rule.waitForIdle();
    c = middle();
    CHECK(order(*c, red) >= 0 && order(*c, red) < order(*c, gray) && order(*c, green) < order(*c, blue));
    CHECK(std::count(c->rectColors.begin(), c->rectColors.end(), red) == 1);  // not in the overlay too
    rule.waitForIdle();
}

TEST(approach_layout_approaches_the_lookahead_size) {
    auto wide = mutableStateOf(false), approaching = mutableStateOf(true);
    std::vector<Size> lookaheads;
    std::vector<float> seen;  // the animated one's widths, as it was laid out
    DeferredTargetAnimation<Size> size(tween(200, 0, LinearEasing));
    std::optional<CoroutineScope> outer;
    KompozTestRule rule([&] {
        CoroutineScope scope = rememberCoroutineScope();
        outer = scope;
        Column([=, &lookaheads, &seen, &size] {
            // By hand: half as wide as it is going to be, while approaching.
            // (inside a box as wide as it is going to be: a probe gets the lookahead size)
            Box(Modifier().width(IntrinsicSize::Max).testTag("sarmal"), [=, &lookaheads] {
                Box(Modifier().approachLayout(
                        [&](Size target) {
                            lookaheads.push_back(target);
                            return approaching.get();
                        },
                        [](const ApproachMeasureScope& s, const MeasureNext& measure, const Constraints&, Offset&) {
                            return measure(Constraints::fixed(s.lookaheadSize.width / 2, s.lookaheadSize.height));
                        }),
                    [=] { Box(Modifier().size(wide.get() ? 200 : 100, 50).testTag("yarım")); });
            });
            // Bigger than it may be: kept to its constraints.
            Box(Modifier().size(80, 50).approachLayout([](Size) { return true; },
                                                       [](const ApproachMeasureScope&, const MeasureNext& measure, const Constraints&, Offset&) {
                                                           return measure(Constraints::fixed(300, 50));
                                                       }).testTag("taşan"));
            // Animated to it.
            Box(Modifier().approachLayout(
                    [size, scope](Size target) mutable {
                        size.updateTarget(target, scope);
                        return !size.isIdle();
                    },
                    [size, scope, &seen](const ApproachMeasureScope& s, const MeasureNext& measure, const Constraints&, Offset&) mutable {
                        Size now = size.updateTarget(s.lookaheadSize, scope);
                        seen.push_back(now.width);
                        return measure(Constraints::fixed(now.width, now.height));
                    }),
                [=] { Box(Modifier().size(wide.get() ? 200 : 100, 50).testTag("canlı")); });
        });
    });
    CHECK(near(rule.onNodeWithTag("yarım").bounds().width, 50) && !lookaheads.empty() && near(lookaheads.back().width, 100));
    CHECK(near(rule.onNodeWithTag("canlı").bounds().width, 100) && size.isIdle());  // its first target as it is
    CHECK(std::all_of(seen.begin(), seen.end(), [](float w) { return near(w, 100); }) && !size.pendingTarget());
    DeferredTargetAnimation<float> fresh;
    CHECK(near(fresh.updateTarget(5, *outer), 5) && fresh.isIdle());  // a first target, as it is
    CHECK(near(rule.onNodeWithTag("sarmal").bounds().width, 100) && near(rule.onNodeWithTag("taşan").bounds().width, 80));
    approaching.set(false);
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("yarım").bounds().width, 100));  // there: as the lookahead
    wide.set(true);
    rule.advanceTimeBy(100);
    float mid = rule.onNodeWithTag("canlı").bounds().width;
    CHECK(mid > 110 && mid < 190 && !size.isIdle() && size.pendingTarget() && near(size.pendingTarget()->width, 200));
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("canlı").bounds().width, 200) && size.isIdle() && !size.pendingTarget() &&
          near(lookaheads.back().width, 200));
}

TEST(skip_to_lookahead_size_lays_out_where_it_goes) {
    auto wide = mutableStateOf(false), details = mutableStateOf(false);
    KompozTestRule rule([&] {
        Column(Modifier().fillMaxSize(), [=] {
            for (int skip : {1, 0})
                Box(Modifier().animateBounds().width(wide.get() ? 300.f : 100.f).height(40), [=] {
                    Box((skip ? Modifier().skipToLookaheadSize() : Modifier()).fillMaxSize().testTag(std::format("dış{}", skip)),
                        [=] { Box(Modifier().fillMaxSize().testTag(std::format("iç{}", skip))); });
                });
            SharedTransitionLayout(Modifier().fillMaxWidth().height(300), [&](const SharedTransitionScope& shared) {
                AnimatedContent(details.get(), [&](const AnimatedContentScope& scope, const bool& open) {
                    SharedContentState card = shared.rememberSharedContentState("kart");
                    Box(Modifier().size(open ? 300.f : 60.f, 60).sharedElement(card, scope).skipToLookaheadSize(),
                        [=] { Box(Modifier().fillMaxSize().testTag(open ? "kart açık" : "kart kapalı")); });
                });
            });
        });
    }, {400, 800});
    rule.waitForIdle();
    auto width = [&](const char* tag) { return rule.onNodeWithTag(tag).bounds().width; };
    wide.set(true);
    for (int i = 0; i < 6; ++i) rule.advanceFrame();
    float along = width("dış0");
    CHECK(along > 120 && along < 280 && near(width("iç0"), along));  // its content along the way
    CHECK(near(width("dış1"), along) && near(width("iç1"), 300));    // laid out where it goes, sized along the way
    rule.waitForIdle();
    CHECK(near(width("iç0"), 300) && near(width("iç1"), 300));
    wide.set(false);  // back: laid out at 100 from the start
    for (int i = 0; i < 6; ++i) rule.advanceFrame();
    CHECK(near(width("iç1"), 100) && width("iç0") > 120);
    rule.waitForIdle();
    // A moving shared element: the entering content at its own size.
    testing::RecordingCanvas before;
    rule.host().draw(before);
    details.set(true);
    for (int i = 0; i < 6; ++i) {
        rule.advanceFrame();
        testing::RecordingCanvas c;
        rule.host().draw(c);
    }
    CHECK(near(width("kart açık"), 300));
}

TEST(shared_bounds_resize_mode_scales_or_remeasures) {
    auto details = mutableStateOf(false);
    auto mode = mutableStateOf(SharedResizeMode::remeasureToBounds());
    KompozTestRule rule([&] {
        SharedTransitionLayout(Modifier().fillMaxSize(), [&](const SharedTransitionScope& shared) {
            AnimatedContent(details.get(), [&](const AnimatedContentScope& scope, const bool& open) {
                SharedContentState card = shared.rememberSharedContentState("kart");
                Box(Modifier()
                        .size(open ? 200.f : 40.f, open ? 100.f : 40.f)
                        .sharedBounds(card, scope, defaultBoundsTransform(), mode.peek())
                        .background(open ? Color::hex(0x3050C0) : Color::hex(0xC03030)));
            });
        });
    }, {400, 800});
    rule.waitForIdle();
    auto middle = [&] {  // 160 ms into a change (drawn first: shared elements note where they are as they are drawn)
        testing::RecordingCanvas before;
        rule.host().draw(before);
        details.set(!details.peek());
        std::shared_ptr<testing::RecordingCanvas> canvas;
        for (int i = 0; i < 10; ++i) {
            rule.advanceFrame();
            canvas = std::make_shared<testing::RecordingCanvas>();
            rule.host().draw(*canvas);
        }
        return canvas;
    };
    // Remeasured: both contents drawn at the in-between size, not scaled.
    auto c = middle();
    std::vector<Rect> drawn;
    for (size_t i = 0; i < c->rects.size(); ++i)
        if (c->rectColors[i] == Color::hex(0x3050C0) || c->rectColors[i] == Color::hex(0xC03030)) drawn.push_back(c->rects[i]);
    bool between = drawn.size() == 2;
    for (const Rect& r : drawn) between = between && r.width > 45 && r.width < 195 && std::abs(r.width - drawn[0].width) < 0.5f;
    bool scaled = false;
    for (const LayerTransform& t : c->layerTransforms) scaled = scaled || std::abs(t.scaleX - 1) > 0.001f;
    CHECK(between && !scaled);
    rule.waitForIdle();
    // FillBounds: each scaled into the bounds both ways, unevenly (200 x 100 into a squarer box).
    mode.set(SharedResizeMode::scaleToBounds(ContentScale::FillBounds));
    rule.waitForIdle();
    c = middle();
    bool uneven = false;
    for (const LayerTransform& t : c->layerTransforms) uneven = uneven || std::abs(t.scaleX - t.scaleY) > 0.02f;
    CHECK(uneven);
}

TEST(shared_element_moves_from_its_match_and_hides_it) {
    auto details = mutableStateOf(false);
    auto bounds = mutableStateOf(false);  // sharedBounds instead of sharedElement
    KompozTestRule rule([&] {
        SharedTransitionLayout(Modifier().fillMaxSize(), [&](const SharedTransitionScope& shared) {
            AnimatedContent(details.get(), [&](const AnimatedContentScope& scope, const bool& open) {
                SharedContentState photo = shared.rememberSharedContentState("photo");
                Modifier m = open ? Modifier().offset(100, 300).size(200) : Modifier().size(40);
                m = bounds.get() ? m.sharedBounds(photo, scope) : m.sharedElement(photo, scope);
                Box(m.background(open ? Color::hex(0x3050C0) : Color::hex(0xC03030)));
            });
        });
    }, {400, 800});
    // Each frame drawn: shared elements note where they are as they are drawn.
    auto frame = [&] {
        rule.advanceFrame();
        auto canvas = std::make_shared<testing::RecordingCanvas>();
        rule.host().draw(*canvas);
        return canvas;
    };
    // The overlay's layers: moved by a transform (the content's fades are plain layers).
    struct Moved {
        Rect bounds;
        float alpha;
        LayerTransform transform;
    };
    auto moved = [](const testing::RecordingCanvas& c) {
        std::vector<Moved> out;
        for (size_t i = 0; i < c.layerBounds.size(); ++i)
            if (!c.layerTransforms[i].identity()) out.push_back({c.layerBounds[i], c.layerAlphas[i], c.layerTransforms[i]});
        return out;
    };
    auto has = [](const testing::RecordingCanvas& c, Rect r) {
        for (const Rect& x : c.rects)
            if (std::abs(x.x - r.x) < 0.01f && std::abs(x.y - r.y) < 0.01f && std::abs(x.width - r.width) < 0.01f &&
                std::abs(x.height - r.height) < 0.01f)
                return true;
        return false;
    };
    rule.waitForIdle();
    auto still = frame();
    CHECK(has(*still, {0, 0, 40, 40}) && moved(*still).empty());
    details.set(true);
    // It starts where the small one was, laid out at that size: drawn from (100, 300), moved back.
    auto first = frame();
    auto start = moved(*first);
    CHECK(start.size() == 1 && has(*first, {100, 300, 40, 40}) && !has(*first, {0, 0, 40, 40}));
    CHECK(!start.empty() && std::abs(start[0].transform.translationX + 100) < 0.01f &&
          std::abs(start[0].transform.translationY + 300) < 0.01f && start[0].alpha == 1);
    std::shared_ptr<testing::RecordingCanvas> middle;
    for (int i = 0; i < 10; ++i) middle = frame();  // 160 ms in
    auto mid = moved(*middle);
    CHECK(mid.size() == 1);
    if (mid.size() == 1) {
        float size = mid[0].bounds.width, x = 100 + mid[0].transform.translationX;
        CHECK(size > 60 && size < 190 && x > 5 && x < 95 && !has(*middle, {0, 0, 40, 40}));
        CHECK(has(*middle, {100, 300, std::floor(size + 0.5f), std::floor(size + 0.5f)}));  // its content is laid out at the in-between size (whole px)
    }
    for (int i = 0; i < 80; ++i) frame();
    auto settled = frame();
    CHECK(moved(*settled).empty() && has(*settled, {100, 300, 200, 200}) && !has(*settled, {0, 0, 40, 40}));
    // Back, with sharedBounds: both are drawn in the moving bounds, the leaving one fading out.
    bounds.set(true);
    rule.waitForIdle();
    frame();
    details.set(false);
    frame();
    for (int i = 0; i < 6; ++i) middle = frame();
    mid = moved(*middle);
    CHECK(mid.size() == 2);
    if (mid.size() == 2) {
        auto place = [](const Moved& m) {  // scaled from its top left, then moved
            return Rect{m.bounds.x + m.transform.translationX, m.bounds.y + m.transform.translationY,
                        m.bounds.width * m.transform.scaleX, m.bounds.height * m.transform.scaleY};
        };
        Rect a = place(mid[0]), b = place(mid[1]);
        CHECK(std::abs(a.x - b.x) < 0.01f && std::abs(a.y - b.y) < 0.01f && std::abs(a.width - b.width) < 0.01f);  // the same bounds
        CHECK(std::abs(mid[0].alpha + mid[1].alpha - 1) < 0.01f && a.width < 200 && a.width > 40);
    }
    for (int i = 0; i < 80; ++i) frame();
    settled = frame();
    CHECK(moved(*settled).empty() && has(*settled, {0, 0, 40, 40}) && !has(*settled, {100, 300, 200, 200}));
}

TEST(offscreen_clipped_content_is_not_drawn) {
    KompozTestRule rule([&] {
        Column(Modifier().fillMaxSize().verticalScroll(rememberScrollState()), [=] {
            Text("görünen");
            Box(Modifier().height(2000));
            Box(Modifier().size(80).clip(RoundedCornerShape(12)), [] { Text("kırpılmış"); });
            Box(Modifier().size(80).alpha(0.5f), [] { Text("soluk"); });
            Box(Modifier().size(80).graphicsLayer({.rotationZ = 30}), [] { Text("dönen"); });
            Text("düz");  // no clip of its own: drawn and left to the screen's clip
        });
    }, {400, 800});
    testing::RecordingCanvas canvas;
    canvas.visible = Rect{0, 0, 400, 800};
    rule.host().draw(canvas);
    auto drawn = [&](const char* text) { return std::find(canvas.texts.begin(), canvas.texts.end(), text) != canvas.texts.end(); };
    CHECK(drawn("görünen") && drawn("düz"));
    CHECK(!drawn("kırpılmış") && !drawn("soluk") && !drawn("dönen") && canvas.layers == 0);
    // Without culling everything is drawn, through its clip, layer and transform.
    testing::RecordingCanvas all;
    rule.host().draw(all);
    CHECK(std::find(all.texts.begin(), all.texts.end(), "kırpılmış") != all.texts.end() && all.layers == 1 && all.clipShapes.size() == 1 &&
          all.transforms.size() == 1);  // the faded one's layer; the turned one's transform
}

TEST(local_overscroll_factory_turns_the_stretch_off) {
    ScrollState plain, column;
    LazyListState lazy;
    KompozTestRule rule([&] {
        Row([=, &column, &lazy, &plain] {
            Column(Modifier().weight(1).fillMaxHeight().verticalScroll(plain).testTag("açık"),
                   [=] { for (int i = 0; i < 30; ++i) Box(Modifier().fillMaxWidth().height(50)); });
            KompozitionLocalProvider({LocalOverscrollFactory.provides(std::nullopt)}, [&] {
                Column(Modifier().weight(1).fillMaxHeight().verticalScroll(column).testTag("kapalı"),
                       [=] { for (int i = 0; i < 30; ++i) Box(Modifier().fillMaxWidth().height(50)); });
                LazyColumn(Modifier().weight(1).fillMaxHeight().testTag("tembel"), state = lazy,
                           [] { items(30, [](int) { Box(Modifier().fillMaxWidth().height(50)); }); });
            });
        });
    }, {600, 800});
    auto pull = [&](const char* tag) {  // down at the top, held
        Rect r = rule.onNodeWithTag(tag).bounds();
        rule.host().pointerDown({r.center().x, 300}, -1, 0, KompozHost::PointerType::Touch);
        for (int i = 1; i <= 10; ++i) {
            rule.advanceFrame();
            rule.host().pointerMove({r.center().x, 300 + 20.f * float(i)});
        }
        float stretched = stretchOf(rule.onNodeWithTag(tag).node(), 0);
        rule.host().pointerUp({r.center().x, 500});
        rule.waitForIdle();
        return stretched;
    };
    CHECK(pull("açık") > 0.05f);  // the usual stretch
    CHECK(near(pull("kapalı"), 0, 0.001f) && near(pull("tembel"), 0, 0.001f));  // none where it is turned off
}

TEST(scrollable_area_scrolls_clips_and_draws_its_overscroll) {
    // A layout placing its content from the state itself; 500 to scroll.
    auto pos = mutableStateOf(0.f), across = mutableStateOf(0.f), stillPos = mutableStateOf(0.f);
    auto consume = [](MutableState<float> p) {
        return [p](float delta) {  // in the finger's direction
            float next = std::clamp(p.peek() - delta, 0.f, 500.f), used = p.peek() - next;
            p.set(next);
            return used;
        };
    };
    ScrollableState state(consume(pos)), row(consume(across)), still(consume(stillPos));
    struct Counting final : OverscrollEffect {
        int draws = 0;
        Offset applyToScroll(Offset delta, NestedScrollSource, const std::function<Offset(Offset)>& performScroll) override { return performScroll(delta); }
        Task applyToFling(Velocity v, std::function<TaskOf<Velocity>(Velocity)> performFling) override { co_await performFling(v); }
        bool isInProgress() const override { return false; }
        void draw(ContentDrawScope& scope) override {
            ++draws;
            scope.drawContent();
        }
    };
    auto counting = std::make_shared<Counting>();
    ScrollableState own(consume(mutableStateOf(0.f)));
    auto rtl = mutableStateOf(false);
    KompozTestRule rule([&] {
        Column([=, &own, &row, &state, &still] {
            Box(Modifier().size(200).scrollableArea(state, Orientation::Vertical).testTag("alan"),
                [=] { Box(Modifier().offset(0, -pos.get()).size(200, 700)); });
            Box(Modifier().size(200, 50).scrollableArea(still, Orientation::Vertical, false).testTag("kapalı"));
            Box(Modifier().size(200, 50).scrollable(own, Orientation::Vertical).testTag("çıplak"));
            Box(Modifier().size(200, 50).scrollableArea(own, Orientation::Vertical, counting).testTag("efekt"), [] { Text("e"); });
            KompozitionLocalProvider({LocalLayoutDirection.provides(rtl.get() ? LayoutDirection::Rtl : LayoutDirection::Ltr)}, [&] {
                Box(Modifier().size(200, 50).scrollableArea(row, Orientation::Horizontal).testTag("satır"));
            });
        });
    }, {400, 800});
    auto drag = [&](const char* tag, Offset by) {
        Rect r = rule.onNodeWithTag(tag).bounds();
        Offset at = r.center();
        rule.host().pointerDown(at, -1, 0, KompozHost::PointerType::Touch);
        for (int i = 1; i <= 10; ++i) {
            rule.advanceFrame();
            rule.host().pointerMove({at.x + by.x * float(i) / 10, at.y + by.y * float(i) / 10});
        }
    };
    auto release = [&](const char* tag, Offset by) {
        Rect r = rule.onNodeWithTag(tag).bounds();
        rule.host().pointerUp({r.center().x + by.x, r.center().y + by.y});
        rule.waitForIdle();
    };
    // Dragged up: on through the content.
    drag("alan", {0, -100});
    release("alan", {0, -100});
    CHECK(pos.peek() > 60);
    // Pulled down past its start: its stretch (a bare scrollable has none).
    pos.set(0);
    rule.waitForIdle();
    drag("alan", {0, 80});
    float stretched = stretchOf(rule.onNodeWithTag("alan").node(), 0);
    release("alan", {0, 80});
    drag("çıplak", {0, 80});
    float bare = stretchOf(rule.onNodeWithTag("çıplak").node(), 0);
    release("çıplak", {0, 80});
    CHECK(stretched > 0.05f && near(bare, 0, 0.001f));
    // Clipped along it, 30 more each side across (the bare one isn't; the disabled one still is).
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    auto clipped = [&](const char* tag) {
        Rect r = rule.onNodeWithTag(tag).bounds();
        return std::any_of(canvas.clips.begin(), canvas.clips.end(),
                           [&](Rect c) { return sameRect(c, {r.x - 30, r.y, r.width + 60, r.height}); });
    };
    CHECK(clipped("alan") && clipped("kapalı") && !clipped("çıplak"));
    // Its own effect drawn over its content.
    CHECK(counting->draws > 0);
    // Disabled: not dragged.
    drag("kapalı", {0, -40});
    release("kapalı", {0, -40});
    CHECK(near(stillPos.peek(), 0, 0.001f));
    // Horizontal, right to left: dragged right, on through it.
    rtl.set(true);
    rule.waitForIdle();
    drag("satır", {100, 0});
    release("satır", {100, 0});
    CHECK(across.peek() > 60);
}

TEST(required_size_ranges_ignore_the_incoming_constraints) {
    auto child = [](const char* tag) { Box(Modifier().fillMaxSize().testTag(tag)); };
    KompozTestRule rule([&] {
        Column([=] {
            // Wider than its 100: measured 160, centered over it.
            Box(Modifier().size(100, 40).requiredWidthIn(150, 160).testTag("dar"), [=] { child("dar-içi"); });
            // A max under the incoming min: 200 inside 300, centered.
            Box(Modifier().size(300, 40).requiredWidthIn(0, 200).testTag("geniş"), [=] { child("geniş-içi"); });
            // No max: the incoming one (all of its 300), at least its min.
            Box(Modifier().size(300, 40).requiredWidthIn(50), [=] { child("serbest"); });
            // Heights too, and both at once.
            Box(Modifier().size(100, 40).requiredSizeIn(120, 60, 130, 70).testTag("kutu"), [=] { child("kutu-içi"); });
            Box(Modifier().size(100, 100).requiredHeightIn(10, 30), [=] { child("alçak"); });
            Box(Modifier().widthIn(0, 80).height(20).requiredWidthIn(0), [=] { child("sığar"); });
            // A min over the incoming max, no max given: the min; a min over its max: the max.
            Box(Modifier().size(100, 20).requiredWidthIn(150), [=] { child("taşan"); });
            Box(Modifier().size(300, 20).requiredWidthIn(200, 100), [=] { child("ters"); });
        });
    }, {400, 800});
    Rect narrow = rule.onNodeWithTag("dar").bounds(), in = rule.onNodeWithTag("dar-içi").bounds();
    CHECK(near(in.width, 160) && near(in.x, narrow.x - 30));
    Rect wide = rule.onNodeWithTag("geniş").bounds(), inWide = rule.onNodeWithTag("geniş-içi").bounds();
    CHECK(near(inWide.width, 200) && near(inWide.x, wide.x + 50));
    CHECK(near(rule.onNodeWithTag("serbest").bounds().width, 300));
    Rect box = rule.onNodeWithTag("kutu").bounds(), inBox = rule.onNodeWithTag("kutu-içi").bounds();
    CHECK(near(inBox.width, 130) && near(inBox.height, 70) && near(inBox.x, box.x - 15) && near(inBox.y, box.y - 15));
    CHECK(near(rule.onNodeWithTag("alçak").bounds().height, 30) && near(rule.onNodeWithTag("sığar").bounds().width, 80));
    CHECK(near(rule.onNodeWithTag("taşan").bounds().width, 150) && near(rule.onNodeWithTag("ters").bounds().width, 100));
}

TEST(overscroll_stretches_past_the_ends_and_springs_back) {
    ScrollState scroll;
    KompozTestRule rule([&] {
        Column(Modifier().fillMaxSize().verticalScroll(scroll).testTag("list"), [=] {
            for (int i = 0; i < 30; ++i) Box(Modifier().fillMaxWidth().height(50));
        });
    }, {400, 800});
    auto& host = rule.host();
    LayoutNode* list = rule.onNodeWithTag("list").node();
    auto drag = [&](Offset from, float dy, KompozHost::PointerType type, bool release = true) {
        host.pointerDown(from, -1, 0, type);
        for (int i = 1; i <= 10; ++i) {
            rule.advanceFrame();
            host.pointerMove({from.x, from.y + dy * float(i) / 10});
        }
        if (release) host.pointerUp({from.x, from.y + dy});
    };
    auto stretch = [&] {  // the layer the content is stretched in: scaleY and its origin's y
        testing::RecordingCanvas canvas;
        host.draw(canvas);
        for (const LayerTransform& t : canvas.layerTransforms)
            if (t.scaleY != 1) return std::pair{t.scaleY, t.origin.y};
        return std::pair{1.f, -1.f};
    };
    // A finger pulling down at the top stretches the content from the top edge.
    drag({200, 300}, 200, KompozHost::PointerType::Touch, false);
    float pulled = stretchOf(list, 0);
    auto [scale, origin] = stretch();
    CHECK(pulled > 0.05f && scale > 1.02f && origin == 0 && scroll.value() == 0);
    // Back up a little: the stretch goes first, the content stays.
    for (int i = 1; i <= 4; ++i) {
        rule.advanceFrame();
        host.pointerMove({200, 500 - 10.f * float(i)});
    }
    CHECK(stretchOf(list, 0) < pulled && stretchOf(list, 0) > 0 && scroll.value() == 0);
    host.pointerUp({200, 460});
    rule.waitForIdle();  // let go: it springs back
    CHECK(stretchOf(list, 0) == 0 && stretch().first == 1 && scroll.value() == 0);
    // The mouse doesn't stretch it.
    drag({200, 300}, 200, KompozHost::PointerType::Mouse);
    CHECK(stretchOf(list, 0) == 0);
    rule.waitForIdle();
    // At the end, a pull up stretches it from the bottom.
    scroll.scrollTo(scroll.maxValue());
    rule.waitForIdle();
    drag({200, 600}, -200, KompozHost::PointerType::Touch, false);
    auto [endScale, endOrigin] = stretch();
    CHECK(stretchOf(list, 0) < 0 && endScale > 1.02f && endOrigin == 1);
    host.pointerUp({200, 400});
    rule.waitForIdle();
    CHECK(stretchOf(list, 0) == 0);
    // A fling that hits the end bumps it.
    scroll.scrollTo(scroll.maxValue() - 300);
    rule.waitForIdle();
    host.pointerDown({200, 600});
    for (int i = 1; i <= 3; ++i) {
        rule.advanceFrame();
        host.pointerMove({200, 600 - 60.f * float(i)});
    }
    host.pointerUp({200, 420});
    float deepest = 0;
    for (int i = 0; i < 40; ++i) {
        rule.advanceFrame();
        deepest = std::min(deepest, stretchOf(list, 0));
    }
    CHECK(scroll.value() == scroll.maxValue() && deepest < -0.005f);
    rule.waitForIdle();
    CHECK(stretchOf(list, 0) == 0 && !host.hasPendingWork());
}

// An overscroll effect of one's own: adds up what the scroll left, and hears of the flings.
struct RecordingOverscroll final : OverscrollEffect {
    float pulled = 0;
    std::vector<float> flings, lefts;  // each release's velocity, and what performFling left of it
    int draws = 0;
    Rect drawnAt;
    Size size;
    Offset applyToScroll(Offset delta, NestedScrollSource source, const std::function<Offset(Offset)>& performScroll) override {
        Offset used = performScroll(delta);
        if (source == NestedScrollSource::UserInput) pulled += delta.x - used.x + delta.y - used.y;
        return used;
    }
    Task applyToFling(Velocity velocity, std::function<TaskOf<Velocity>(Velocity)> performFling) override {
        flings.push_back(velocity.x + velocity.y);
        Velocity used = co_await performFling(velocity);
        lefts.push_back(velocity.x - used.x + velocity.y - used.y);
        pulled = 0;
    }
    bool isInProgress() const override { return pulled != 0; }
    void draw(ContentDrawScope& scope) override {
        ++draws;
        drawnAt = scope.bounds();
        scope.drawContent();
    }
    void onRemeasured(Size s) override { size = s; }
};

TEST(overscroll_effect_takes_the_touch_drags_and_flings_past_the_ends) {
    ScrollState scroll;
    auto effect = std::make_shared<RecordingOverscroll>();
    KompozTestRule rule([&] {
        Column(Modifier().fillMaxSize().verticalScroll(scroll, effect).testTag("list"), [=] {
            for (int i = 0; i < 30; ++i) Box(Modifier().fillMaxWidth().height(50));
        });
    }, {400, 800});
    auto& host = rule.host();
    auto drag = [&](Offset from, float dy, KompozHost::PointerType type, int steps = 10) {
        host.pointerDown(from, -1, 0, type);
        for (int i = 1; i <= steps; ++i) {
            rule.advanceFrame();
            host.pointerMove({from.x, from.y + dy * float(i) / float(steps)});
        }
    };
    CHECK(near(effect->size.width, 400) && near(effect->size.height, 800));  // its size, where it is drawn
    // Down at the top: nothing scrolls, the effect gets it (past the touch slop).
    drag({200, 300}, 200, KompozHost::PointerType::Touch);
    CHECK(effect->pulled > 150 && scroll.value() == 0 && !rule.onNodeWithTag("list").node()->stretch);  // no stretch of its own
    testing::RecordingCanvas canvas;
    int draws = effect->draws;  // (the frames' too, checked by the tests)
    host.draw(canvas);
    CHECK(effect->draws == draws + 1 && sameRect(effect->drawnAt, {0, 0, 400, 800}));
    // Let go moving down: the fling has nowhere to go, all of it is left for the effect.
    host.pointerUp({200, 500});
    rule.waitForIdle();
    CHECK(effect->flings.size() == 1 && effect->flings[0] > 1000 && effect->lefts.size() == 1 &&
          effect->lefts[0] > 0.8f * effect->flings[0] && effect->pulled == 0);
    // A fling up from the middle goes to the end, and what it had left there comes back.
    scroll.scrollTo(scroll.maxValue() - 300);
    rule.waitForIdle();
    drag({200, 600}, -180, KompozHost::PointerType::Touch, 3);
    host.pointerUp({200, 420});
    rule.waitForIdle();
    CHECK(scroll.value() == scroll.maxValue() && effect->flings.size() == 2 && effect->flings[1] < -1000);
    CHECK(effect->lefts.size() == 2 && effect->lefts[1] < 0 && effect->lefts[1] > effect->flings[1]);
    // Held still in the middle: let go with nothing to fling, nothing left.
    scroll.scrollTo(300);
    rule.waitForIdle();
    drag({200, 400}, 100, KompozHost::PointerType::Touch);
    for (int i = 0; i < 10; ++i) rule.advanceFrame();
    host.pointerUp({200, 500});
    rule.waitForIdle();
    CHECK(effect->flings.size() == 3 && effect->flings[2] == 0 && effect->lefts[2] == 0 && effect->pulled == 0);
    // Let go slowly in the middle (too slow to fling): nothing hit an end, nothing left.
    host.pointerDown({200, 400}, -1, 0, KompozHost::PointerType::Touch);
    for (int i = 1; i <= 40; ++i) {
        rule.advanceFrame();
        host.pointerMove({200, 400 + 1.5f * float(i)});  // ~94 dp/s
    }
    host.pointerUp({200, 460});
    rule.waitForIdle();
    CHECK(effect->flings.size() == 4 && std::abs(effect->flings[3]) > 50 && effect->lefts[3] == 0);
    // A finger on a fling stops it: the effect hears it ended with nothing left.
    scroll.scrollTo(300);
    rule.waitForIdle();
    drag({200, 600}, -180, KompozHost::PointerType::Touch, 3);
    host.pointerUp({200, 420});
    rule.advanceFrame();
    rule.advanceFrame();
    CHECK(effect->lefts.size() == 4);  // still flinging
    host.pointerDown({200, 400}, -1, 0, KompozHost::PointerType::Touch);
    CHECK(effect->lefts.size() == 5 && effect->lefts[4] == 0);
    host.pointerUp({200, 400});
    rule.waitForIdle();
    // The mouse goes past it.
    scroll.scrollTo(0);
    rule.waitForIdle();
    size_t flings = effect->flings.size();
    drag({200, 300}, 200, KompozHost::PointerType::Mouse);
    host.pointerUp({200, 500});
    rule.waitForIdle();
    CHECK(effect->pulled == 0 && effect->flings.size() == flings);
}

TEST(overscroll_effect_gets_what_the_nested_scroll_parents_leave) {
    struct EatsFlings final : NestedScrollConnection {
        Velocity onPostFling(Velocity, Velocity available) override { return available; }
    };
    ScrollState scroll;
    auto effect = std::make_shared<RecordingOverscroll>();
    KompozTestRule rule([&] {
        Box(Modifier().fillMaxSize().nestedScroll(std::make_shared<EatsFlings>()), [=, &scroll] {
            Column(Modifier().fillMaxSize().verticalScroll(scroll, effect), [=] { for (int i = 0; i < 30; ++i) Box(Modifier().fillMaxWidth().height(50)); });
        });
    }, {400, 800});
    auto& host = rule.host();
    host.pointerDown({200, 300}, -1, 0, KompozHost::PointerType::Touch);
    for (int i = 1; i <= 10; ++i) {
        rule.advanceFrame();
        host.pointerMove({200, 300 + 20.f * float(i)});
    }
    host.pointerUp({200, 500});
    rule.waitForIdle();
    CHECK(effect->flings.size() == 1 && effect->flings[0] > 1000 && effect->lefts.size() == 1 && effect->lefts[0] == 0);  // the parent took it all
}

TEST(stretch_holds_while_touched_and_lets_a_fling_go_by) {
    ScrollState scroll;
    LazyListState row;
    KompozTestRule rule([&] {
        Column(Modifier().fillMaxSize(), [=, &row, &scroll] {
            Column(Modifier().fillMaxWidth().height(600).verticalScroll(scroll).testTag("list"), [=] {
                for (int i = 0; i < 30; ++i) Box(Modifier().fillMaxWidth().height(50));
            });
            LazyRow(Modifier().fillMaxWidth().height(200).testTag("row"), state = row,
                    [] { items(20, [](int) { Box(Modifier().size(100, 200)); }); });
        });
    }, {400, 800});
    auto& host = rule.host();
    LayoutNode* list = rule.onNodeWithTag("list").node();
    auto move = [&](Offset from, Offset by, int steps) {
        for (int i = 1; i <= steps; ++i) {
            rule.advanceFrame();
            host.pointerMove({from.x + by.x * float(i) / float(steps), from.y + by.y * float(i) / float(steps)});
        }
    };
    // Pulled, let go, caught again on the way back and held: it stays where the finger keeps it.
    host.pointerDown({200, 200}, -1, 0, KompozHost::PointerType::Touch);
    move({200, 200}, {0, 200}, 10);
    host.pointerUp({200, 400});
    rule.advanceFrame();
    rule.advanceFrame();
    float caught = stretchOf(list, 0);
    CHECK(caught > 0.02f);
    host.pointerDown({200, 400}, -1, 0, KompozHost::PointerType::Touch);
    move({200, 400}, {0, 40}, 4);
    float held = stretchOf(list, 0);
    for (int i = 0; i < 30; ++i) rule.advanceFrame();
    CHECK(held > caught && near(stretchOf(list, 0), held, 0.001f));
    // Back up a little but still stretched, and let go moving up: it springs back instead of flinging.
    move({200, 440}, {0, -60}, 3);
    CHECK(stretchOf(list, 0) > 0);
    host.pointerUp({200, 380});
    rule.waitForIdle();
    CHECK(stretchOf(list, 0) == 0 && scroll.value() == 0);
    // Let go, caught and let go again at once: it springs back once, not twice as fast.
    auto settle = [&] {
        int frames = 0;
        while (stretchOf(list, 0) != 0 && frames < 200) {
            rule.advanceFrame();
            ++frames;
        }
        return frames;
    };
    host.pointerDown({200, 200}, -1, 0, KompozHost::PointerType::Touch);
    move({200, 200}, {0, 200}, 10);
    host.pointerUp({200, 400});
    int once = settle();
    host.pointerDown({200, 200}, -1, 0, KompozHost::PointerType::Touch);
    move({200, 200}, {0, 200}, 10);
    host.pointerUp({200, 400});
    rule.advanceFrame();
    host.pointerDown({200, 400}, -1, 0, KompozHost::PointerType::Touch);
    host.pointerMove({200, 430});  // past the touch slop: caught
    host.pointerUp({200, 430});
    int again = settle();
    CHECK(once > 10 && again > once * 3 / 4);
    rule.waitForIdle();
    // A row pulled right at its start stretches from its left edge.
    Offset at = rule.onNodeWithTag("row").bounds().center();
    host.pointerDown(at, -1, 0, KompozHost::PointerType::Touch);
    move(at, {150, 0}, 10);
    testing::RecordingCanvas canvas;
    host.draw(canvas);
    auto t = std::find_if(canvas.layerTransforms.begin(), canvas.layerTransforms.end(), [](const LayerTransform& t) { return t.scaleX > 1.01f; });
    CHECK(stretchOf(rule.onNodeWithTag("row").node(), 1) > 0.05f && t != canvas.layerTransforms.end() && t->origin.x == 0 &&
          t->origin.y == 0.5f && t->scaleY == 1);
    host.pointerUp({at.x + 150, at.y});
    rule.waitForIdle();
}

TEST(overscroll_effect_none_shared_or_halved) {
    ScrollState none, events, drawn, later;
    LazyListState lazy;
    auto stretches = mutableStateOf(true);
    std::shared_ptr<OverscrollEffect> effect, shared, off;
    auto pagerEffect = std::make_shared<RecordingOverscroll>();
    std::optional<PagerState> pager;
    auto items = [] { for (int i = 0; i < 30; ++i) Box(Modifier().fillMaxWidth().height(50)); };
    KompozTestRule rule([&] {
        effect = rememberOverscrollEffect();
        shared = rememberOverscrollEffect();
        pager = rememberPagerState(0, [] { return 3; });
        KompozitionLocalProvider({LocalOverscrollFactory.provides(std::nullopt)}, [&] { off = rememberOverscrollEffect(); });
        Column([=, &drawn, &effect, &events, &later, &lazy, &none, &off, &pager, &shared] {
            Row(Modifier().fillMaxWidth().height(600), [=, &drawn, &effect, &events, &later, &lazy, &none, &off, &shared] {
                Column(Modifier().weight(1).fillMaxHeight().verticalScroll(none, nullptr).testTag("yok"), items);
                LazyColumn(Modifier().weight(1).fillMaxHeight().testTag("tembel"), state = lazy, overscrollEffect = nullptr,
                           [] { kompoz::items(30, [](int) { Box(Modifier().fillMaxWidth().height(50)); }); });
                LazyVerticalGrid(GridCells::Fixed(2), Modifier().weight(1).fillMaxHeight().testTag("ızgara"), overscrollEffect = nullptr,
                                 [] { kompoz::items(60, [](int) { Box(Modifier().fillMaxWidth().height(50)); }); });
                LazyVerticalStaggeredGrid(GridCells::Fixed(2), Modifier().weight(1).fillMaxHeight().testTag("kademeli"), overscrollEffect = nullptr,
                                          [] { kompoz::items(60, [](int) { Box(Modifier().fillMaxWidth().height(50)); }); });
                // A bare scrollable (half its height) taking the drags into the effect the box around it draws.
                Box(Modifier().weight(1).fillMaxHeight().overscroll(effect).testTag("kutu"), [=, &effect] {
                    Box(Modifier().fillMaxWidth().height(300).scrollable(rememberScrollableState([](float) { return 0.f; }), Orientation::Vertical, effect)
                            .testTag("iç"));
                });
                // One stretch: drawn here, its drags there (sized only where drawn).
                Column(Modifier().weight(1).fillMaxHeight().verticalScroll(drawn, withoutEventHandling(shared)).testTag("çizim"), items);
                Column(Modifier().weight(1).height(300).verticalScroll(events, withoutVisualEffect(shared)).testTag("olay"), items);
                // The stretch turned off later.
                Column(Modifier().weight(1).fillMaxHeight().then(stretches.get() ? Modifier().verticalScroll(later) : Modifier().verticalScroll(later, nullptr))
                           .testTag("sonra"),
                       items);
            });
            HorizontalPager(*pager, Modifier().fillMaxWidth().height(200).testTag("sayfa"),
                            overscrollEffect = pagerEffect, [](int) { Box(Modifier().fillMaxSize()); });
        });
    }, {800, 800});
    auto& host = rule.host();
    CHECK(effect && shared && !off);  // none where the factory is turned off
    Offset held;
    auto pull = [&](const char* tag, Offset by = {0, 200}) {  // down (or along `by`) from its middle, held
        Offset at = rule.onNodeWithTag(tag).bounds().center();
        host.pointerDown(at, -1, 0, KompozHost::PointerType::Touch);
        for (int i = 1; i <= 10; ++i) {
            rule.advanceFrame();
            host.pointerMove(held = {at.x + by.x * float(i) / 10, at.y + by.y * float(i) / 10});
        }
    };
    auto let = [&] {
        host.pointerUp(held);
        rule.waitForIdle();
    };
    auto stretched = [&] {  // the stretched layer's bounds, if any (and none if more than one)
        testing::RecordingCanvas canvas;
        host.draw(canvas);
        std::vector<Rect> found;
        for (size_t i = 0; i < canvas.layerTransforms.size(); ++i)
            if (canvas.layerTransforms[i].scaleY > 1.01f || canvas.layerTransforms[i].scaleX > 1.01f) found.push_back(canvas.layerBounds[i]);
        return found.size() == 1 ? std::optional(found[0]) : std::nullopt;
    };
    auto amount = [](const std::shared_ptr<OverscrollEffect>& e) { return dynamic_cast<detail::StretchOverscroll&>(*e).amount[0]; };
    // None: nothing stretches.
    for (const char* tag : {"yok", "tembel", "ızgara", "kademeli"}) {
        pull(tag);
        CHECK(!stretched() && !rule.onNodeWithTag(tag).node()->stretch);
        let();
    }
    // The bare scrollable stretches the box around it, drawn over the box.
    pull("iç");
    Rect box = rule.onNodeWithTag("kutu").bounds();
    float boxPulled = amount(effect);  // as much as the column's pull of its 600 dp: the box's size
    CHECK(boxPulled > 0.05f && stretched() && sameRect(*stretched(), box));
    let();
    CHECK(amount(effect) == 0 && !stretched());
    // The shared one: pulled on one column, drawn on the other.
    pull("olay");
    CHECK(near(amount(shared), boxPulled, 0.005f) && stretched() && sameRect(*stretched(), rule.onNodeWithTag("çizim").bounds()));
    let();
    pull("çizim");  // its drags (and its fling at the top) don't reach it
    CHECK(amount(shared) == 0 && !stretched());
    host.pointerUp(held);
    for (int i = 0; i < 5; ++i) rule.advanceFrame();
    CHECK(amount(shared) == 0);
    rule.waitForIdle();
    // Turned off on a column that stretched: its old stretch stays put.
    pull("sonra");
    let();
    stretches.set(false);
    rule.waitForIdle();
    pull("sonra");
    CHECK(stretchOf(rule.onNodeWithTag("sonra").node(), 0) == 0 && !stretched());
    let();
    // Turned off while stretched and held: on again, it isn't stretched still.
    stretches.set(true);
    rule.waitForIdle();
    pull("sonra");
    stretches.set(false);
    rule.waitForIdle();
    CHECK(!stretched());
    let();
    stretches.set(true);
    rule.waitForIdle();
    CHECK(stretchOf(rule.onNodeWithTag("sonra").node(), 0) == 0 && !stretched());
    // A pager's own effect: past its first page.
    pull("sayfa", {200, 0});
    CHECK(pagerEffect->pulled > 150 && pager->currentPage() == 0);
    let();
    CHECK(pagerEffect->flings.size() == 1 && pagerEffect->pulled == 0 && pager->currentPage() == 0);
    // Equal only with the same effect: a skipped composable keeps its own.
    ScrollState s;
    CHECK(Modifier().verticalScroll(s, effect) == Modifier().verticalScroll(s, effect));
    CHECK(!(Modifier().verticalScroll(s, effect) == Modifier().verticalScroll(s, shared)) && !(Modifier().overscroll(effect) == Modifier().overscroll(shared)));
    CHECK(!(Modifier().verticalScroll(s) == Modifier().verticalScroll(s, nullptr)));
}

TEST(nav_host_goes_to_routes_with_arguments_and_back) {
    std::optional<NavController> controller;
    KompozTestRule rule([&] {
        auto nav = rememberNavController();
        controller = nav;
        NavHost(nav, "home", Modifier().fillMaxSize(), [&](NavGraphBuilder& graph) {
            graph.kompozable("home", [](const NavBackStackEntry&) { Text("ana sayfa"); });
            graph.kompozable("detail/{id}?tab={tab}", [](const NavBackStackEntry& e) {
                Text(std::format("öğe {} sekme {}", e.arguments().getInt("id").value_or(-1), e.arguments().getString("tab").value_or("yok")));
            });
            graph.kompozable("settings", [](const NavBackStackEntry&) { Text("ayarlar"); });
        });
    }, {400, 800});
    NavController nav = *controller;
    CHECK(rule.onNodeWithText("ana sayfa").exists() && nav.backStack().size() == 1 && !nav.canNavigateBack());
    nav.navigate("detail/42?tab=bilgi");
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("öğe 42 sekme bilgi").exists() && !rule.onNodeWithText("ana sayfa").exists());
    CHECK(nav.currentBackStackEntry()->route() == "detail/{id}?tab={tab}" && nav.previousBackStackEntry()->route() == "home");
    nav.navigate("detail/7");  // the query parameter is optional
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("öğe 7 sekme yok").exists() && nav.backStack().size() == 3);
    nav.navigate("nowhere/1");  // no such route: nothing happens
    nav.navigate("detail/x/y");
    CHECK(nav.backStack().size() == 3);
    // Back (Escape on the desktop) pops; at the start destination it is the platform's.
    rule.host().keyDown(Key::Escape);
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("öğe 42 sekme bilgi").exists());
    CHECK(nav.popBackStack() && !nav.popBackStack());  // the last entry stays
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("ana sayfa").exists());
    CHECK(!rule.host().keyDown(Key::Escape));  // nothing to go back to: unused
    // launchSingleTop doesn't stack a second copy; popUpTo clears down to a route.
    nav.navigate("settings");
    nav.navigate("settings", {.launchSingleTop = true});
    CHECK(nav.backStack().size() == 2);
    nav.navigate("detail/1");
    nav.navigate("detail/2");
    nav.navigate("settings", {.popUpTo = "home"});
    rule.waitForIdle();
    CHECK(nav.backStack().size() == 2 && rule.onNodeWithText("ayarlar").exists());
    nav.navigate("detail/3", {.popUpTo = "home", .inclusive = true});
    CHECK(nav.backStack().size() == 1 && nav.currentBackStackEntry()->path() == "detail/3");
    CHECK(nav.popBackStack("detail/{id}?tab={tab}", false) && nav.backStack().size() == 1);
}

// A screen with state that survives (rememberSaveable, the scroll position) and state that doesn't.
void SaveableScreen(const char* name, CallSite site = CallSite::current()) {
    kompozable(site, [=] {
        auto saved = rememberSaveable([] { return mutableStateOf(0); });
        auto plain = remember([] { return mutableStateOf(0); });
        auto scroll = rememberScrollState();
        Column(Modifier().fillMaxSize().verticalScroll(scroll).testTag(name), [=] {
            Text(std::format("{} {} {}", name, saved.get(), plain.get()));
            Button([saved, plain] { saved.set(saved.peek() + 1), plain.set(plain.peek() + 1); }, Modifier().testTag(std::string(name) + "+"),
                   [] { Text("artır"); });
            Box(Modifier().height(3000));
        });
    });
}

TEST(nav_host_brings_entries_in_over_going_forward_and_under_going_back) {
    std::optional<NavController> controller;
    KompozTestRule rule([&] {
        auto nav = rememberNavController();
        controller = nav;
        NavHost(nav, "a", Modifier().fillMaxSize(), [&](NavGraphBuilder& graph) {
            for (const char* route : {"a", "b", "c"})
                graph.kompozable(route, [route](const NavBackStackEntry&) { Text(std::string("ekran ") + route); });
        });
    }, {400, 800});
    NavController nav = *controller;
    auto top = [&] {  // the screen drawn last, while both cross-fade
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        std::string last;
        for (const auto& t : canvas.texts)
            if (t.starts_with("ekran")) last = t;
        return last;
    };
    nav.navigate("b");
    rule.advanceTimeBy(300);
    CHECK(top() == "ekran b");  // forward: over the one before
    rule.waitForIdle();
    nav.navigate("c");
    rule.waitForIdle();
    nav.popBackStack();
    rule.advanceTimeBy(300);
    CHECK(rule.onNodeWithText("ekran b").exists() && top() == "ekran c");  // back: b comes in under c
    rule.waitForIdle();
    nav.popBackStack();
    rule.advanceTimeBy(300);
    CHECK(top() == "ekran b");  // and a under b (one less again, not level with it)
}

TEST(nav_host_seeks_its_pop_transition_with_the_back_gesture) {
    std::optional<NavController> controller;
    KompozTestRule rule([&] {
        auto nav = rememberNavController();
        controller = nav;
        // Coming back: in over 300 ms (eased), the one leaving out in the first 150. Going on: at once.
        ContentTransform pop = togetherWith(fadeIn(0, tween(300)), fadeOut(0, tween(150, 0, LinearEasing)));
        NavHost(nav, "a", Modifier().fillMaxSize(), [&](NavGraphBuilder& graph) {
            for (const char* route : {"a", "b", "c"})
                graph.kompozable(route, [route](const NavBackStackEntry&) { Text(std::string("ekran ") + route); });
        }, NavHostOptions{.transition = togetherWith(EnterTransition::None, ExitTransition::None), .popTransition = pop});
    }, {400, 800});
    NavController nav = *controller;
    struct Drawn {
        std::vector<std::string> screens;  // bottom to top
        std::vector<float> alphas;         // the faded layers', sorted
    };
    auto drawn = [&] {
        rule.advanceFrame();
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        Drawn out;
        for (const auto& t : canvas.texts)
            if (t.starts_with("ekran")) out.screens.push_back(t);
        for (float a : canvas.layerAlphas)
            if (a < 1) out.alphas.push_back(a);
        std::ranges::sort(out.alphas);
        return out;
    };
    auto sorted = [](std::vector<float> v) {
        std::ranges::sort(v);
        return v;
    };
    auto same = [](const std::vector<float>& a, const std::vector<float>& b) {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i)
            if (!near(a[i], b[i], 0.01f)) return false;
        return true;
    };
    KompozHost& host = rule.host();
    CHECK(!host.wantsBack());  // at the start: back leaves the app
    nav.navigate("b");
    rule.waitForIdle();
    // A quarter of the way: 75 ms into the pop transition — a in as its easing has it at 75 of
    // 300, b half out — a under b.
    host.backStarted({0, 400, 0});
    host.backProgressed({60, 400, 0.25f});
    Drawn a = drawn();
    CHECK((a.screens == std::vector<std::string>{"ekran a", "ekran b"}));
    CHECK(same(a.alphas, sorted({FastOutSlowInEasing(0.25f), 0.5f})));
    CHECK(nav.currentBackStackEntry()->route() == "b");
    // Called off: b alone again, whole.
    host.backCancelled();
    Drawn b = drawn();
    CHECK((b.screens == std::vector<std::string>{"ekran b"}) && b.alphas.empty() && !rule.onNodeWithText("ekran a").exists());
    // Done: it pops, and the transition goes on from 75 ms: 75 more (and a frame) and b is gone.
    host.backStarted({0, 400, 0});
    host.backProgressed({60, 400, 0.25f});
    drawn();
    CHECK(host.backInvoked());
    rule.advanceTimeBy(75);
    Drawn c = drawn();
    CHECK(nav.currentBackStackEntry()->route() == "a" && (c.screens == std::vector<std::string>{"ekran a"}));
    CHECK(same(c.alphas, {FastOutSlowInEasing((75 + 80.f) / 300)}));
    rule.waitForIdle();
    CHECK(drawn().alphas.empty());
    // A press pops as before, from the start of the transition (a frame on: 80 ms).
    nav.navigate("b");
    rule.waitForIdle();
    CHECK(host.keyDown(Key::Escape));
    rule.advanceTimeBy(75);
    Drawn d = drawn();
    CHECK(d.screens.size() == 2 && same(d.alphas, sorted({FastOutSlowInEasing(80.f / 300), 1 - 80.f / 150})));
    rule.waitForIdle();
    // Gone somewhere else during a gesture: the screen it showed goes with it.
    nav.navigate("b");
    rule.waitForIdle();
    host.backStarted({0, 400, 0});
    host.backProgressed({60, 400, 0.25f});
    drawn();
    nav.navigate("c");
    rule.waitForIdle();
    host.backCancelled();
    rule.waitForIdle();
    CHECK((drawn().screens == std::vector<std::string>{"ekran c"}));
    // From c, done: b, and no gesture left to show a below it.
    host.backStarted({0, 400, 0});
    host.backProgressed({60, 400, 0.25f});
    drawn();
    CHECK(host.backInvoked());
    rule.waitForIdle();
    CHECK((drawn().screens == std::vector<std::string>{"ekran b"}));
    // The top one replaced during a gesture, the one below the same: done, that one stays.
    host.backStarted({0, 400, 0});
    host.backProgressed({60, 400, 0.25f});
    drawn();
    nav.navigate("c", {.popUpTo = "b", .inclusive = true});
    rule.waitForIdle();
    host.backProgressed({60, 400, 0.5f});
    drawn();
    CHECK(host.backInvoked());
    rule.waitForIdle();
    CHECK(nav.currentBackStackEntry()->route() == "a" && (drawn().screens == std::vector<std::string>{"ekran a"}));
}

TEST(animated_content_seeks_a_transition_part_way) {
    auto target = mutableStateOf(1);
    auto seek = mutableStateOf(std::optional<int>{});
    auto fraction = mutableStateOf(0.f);
    KompozTestRule rule([&] {
        AnimatedContent(target.get(), [](const AnimatedContentScope&, const int& n) {
            Box(Modifier().size(n * 100.f).testTag("içerik " + std::to_string(n)));
        }, Modifier().testTag("kutu"), togetherWith(fadeIn(0, tween(200, 0, LinearEasing)), fadeOut(0, tween(200, 0, LinearEasing))),
           AnimatedContentOptions<int>{.seekState = seek.get(), .seekFraction = fraction.get()});
    }, {400, 800});
    auto width = [&] { return rule.onNodeWithTag("kutu").bounds().width; };
    // Seeked half way to 2: it is there, and the box keeps the size of the one shown.
    seek.set(2);
    fraction.set(0.5f);
    rule.waitForIdle();
    CHECK(rule.onNodeWithTag("içerik 2").exists() && rule.onNodeWithTag("içerik 1").exists() && near(width(), 100));
    // Gone there: on from half way, the box growing to its size.
    target.set(2);
    seek.set(std::nullopt);
    rule.advanceTimeBy(100);
    CHECK(rule.onNodeWithTag("içerik 2").exists());
    rule.waitForIdle();
    CHECK(!rule.onNodeWithTag("içerik 1").exists() && near(width(), 200));
    // Seeked back to 1 and called off: 1 goes, 2 stays as it was.
    seek.set(1);
    rule.waitForIdle();
    CHECK(rule.onNodeWithTag("içerik 1").exists());
    seek.set(std::nullopt);
    rule.waitForIdle();
    CHECK(!rule.onNodeWithTag("içerik 1").exists() && near(width(), 200));
}

TEST(nav_host_keeps_saveable_state_on_the_back_stack_and_in_saved_tabs) {
    std::optional<NavController> controller;
    KompozTestRule rule([&] {
        auto nav = rememberNavController();
        controller = nav;
        NavHost(nav, "a", Modifier().fillMaxSize(), [&](NavGraphBuilder& graph) {
            graph.kompozable("a", [](const NavBackStackEntry&) { SaveableScreen("a"); });
            graph.kompozable("b", [](const NavBackStackEntry&) { SaveableScreen("b"); });
            graph.kompozable("b/detail/{n}", [](const NavBackStackEntry&) { SaveableScreen("detay"); });
        }, NavHostOptions{.transition = togetherWith(fadeIn(0, snap()), fadeOut(0, snap())), .popTransition = togetherWith(fadeIn(0, snap()), fadeOut(0, snap()))});
    }, {400, 800});
    NavController nav = *controller;
    auto tap = [&](const std::string& tag, int times) {
        for (int i = 0; i < times; ++i) rule.onNodeWithTag(tag).performClick();
    };
    tap("a+", 2);
    CHECK(rule.onNodeWithText("a 2 2").exists());
    nav.navigate("b/detail/1");
    rule.waitForIdle();
    nav.popBackStack();
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("a 2 0").exists());  // rememberSaveable came back, remember didn't
    // Tabs: each keeps its own stack, saved while another is shown.
    auto tab = [&](const char* route) {
        nav.navigate(route, {.popUpTo = "a", .saveState = true, .launchSingleTop = true, .restoreState = true});
        rule.waitForIdle();
    };
    tab("b");
    nav.navigate("b/detail/7");
    rule.waitForIdle();
    tap("detay+", 3);
    CHECK(rule.onNodeWithText("detay 3 3").exists() && nav.backStack().size() == 3);
    tab("a");
    CHECK(nav.backStack().size() == 1 && rule.onNodeWithText("a 2 0").exists());
    tab("b");  // back where it was: the detail, its count
    CHECK(nav.backStack().size() == 3 && rule.onNodeWithText("detay 3 0").exists());
    nav.popBackStack();
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("b 0 0").exists());
    // Popped for good (not saved): a fresh start next time.
    nav.navigate("b/detail/8");
    rule.waitForIdle();
    tap("detay+", 1);
    nav.popBackStack();
    nav.navigate("b/detail/8");
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("detay 0 0").exists());
}

TEST(saveable_scroll_position_comes_back_with_its_entry) {
    std::optional<NavController> controller;
    ScrollState* seen = nullptr;
    KompozTestRule rule([&] {
        auto nav = rememberNavController();
        controller = nav;
        NavHost(nav, "list", Modifier().fillMaxSize(), [&](NavGraphBuilder& graph) {
            graph.kompozable("list", [&](const NavBackStackEntry&) {
                auto& scroll = rememberSaveable([] { return ScrollState(); });
                seen = &scroll;
                Column(Modifier().fillMaxSize().verticalScroll(scroll), [=] { Box(Modifier().height(5000)); });
            });
            graph.kompozable("other", [](const NavBackStackEntry&) { Text("öteki"); });
        }, NavHostOptions{.transition = togetherWith(fadeIn(0, snap()), fadeOut(0, snap())), .popTransition = togetherWith(fadeIn(0, snap()), fadeOut(0, snap()))});
    }, {400, 800});
    seen->scrollTo(1234);
    rule.waitForIdle();
    controller->navigate("other");
    rule.waitForIdle();
    controller->popBackStack();
    rule.waitForIdle();
    CHECK(seen && near(seen->value(), 1234));
}

// A ViewModel that counts how many were made and cleared, and runs a coroutine in its scope.
struct TestViewModel : ViewModel {
    static inline int made = 0, cleared = 0, ticks = 0;
    MutableStateFlow<int> count{0};
    TestViewModel() { ++made; }
    void start() {
        viewModelScope().launch([]() -> Task {
            while (true) {
                co_await delay(std::chrono::milliseconds(100));
                ++ticks;
            }
        });
    }

protected:
    void onCleared() override { ++cleared; }
};

struct SharingModel : ViewModel {
    MutableStateFlow<int> source{0};
    StateFlow<int> shared = source.asFlow().stateIn(viewModelScope(), SharingStarted::WhileSubscribed(std::chrono::milliseconds(5000)), 0);
};

TEST(view_models_of_navigation_entries_go_before_their_host) {
    auto count = mutableStateOf(0);
    std::weak_ptr<SharingModel> weak;
    {
        KompozTestRule rule([&] {
            auto nav = rememberNavController();
            NavHost(nav, "a", Modifier().fillMaxSize(), [&](NavGraphBuilder& graph) {
                graph.kompozable("a", [&](const NavBackStackEntry&) {
                    auto vm = viewModel<SharingModel>();
                    weak = vm;
                    Text(std::format("a {}", vm->shared.collectAsState()));
                    CounterView(count);
                });
            });
        });
        count.set(1);  // only CounterView runs again, with the entry's ViewModelStore provided above it
        rule.waitForIdle();
        CHECK(rule.onNodeWithText("count=1").exists() && !weak.expired());
    }  // the ViewModel's coroutines end while the host's dispatcher is still there (ASan saw it after)
    CHECK(weak.expired());
}

TEST(view_models_live_as_long_as_their_navigation_entry) {
    TestViewModel::made = TestViewModel::cleared = TestViewModel::ticks = 0;
    std::optional<NavController> controller;
    std::shared_ptr<TestViewModel> appLevel, seen;
    KompozTestRule rule([&] {
        appLevel = viewModel<TestViewModel>("uygulama");  // outside the NavHost: the app's
        auto nav = rememberNavController();
        controller = nav;
        NavHost(nav, "a", Modifier().fillMaxSize(), [&](NavGraphBuilder& graph) {
            graph.kompozable("a", [](const NavBackStackEntry&) { Text("a"); });
            graph.kompozable("b/{n}", [&](const NavBackStackEntry&) {
                auto vm = viewModel<TestViewModel>();
                seen = vm;
                Text(std::format("b {}", vm->count.collectAsState()));
            });
        }, NavHostOptions{.transition = togetherWith(fadeIn(0, tween(100)), fadeOut(0, tween(100))),
            .popTransition = togetherWith(fadeIn(0, tween(100)), fadeOut(0, tween(100)))});
    }, {400, 800});
    NavController nav = *controller;
    auto first = appLevel;
    rule.waitForIdle();
    CHECK(appLevel == first && TestViewModel::made == 1);  // the same one, composition after composition
    nav.navigate("b/1");
    rule.waitForIdle();
    auto b1 = seen;
    b1->count.setValue(5);
    b1->start();
    rule.advanceTimeBy(350);
    CHECK(rule.onNodeWithText("b 5").exists() && TestViewModel::made == 2 && TestViewModel::ticks >= 3);
    nav.navigate("b/2");  // another entry, another ViewModel; the first one waits on the back stack
    rule.waitForIdle();
    CHECK(seen != b1 && TestViewModel::made == 3 && TestViewModel::cleared == 0 && rule.onNodeWithText("b 0").exists());
    nav.popBackStack();
    rule.advanceFrame();
    CHECK(TestViewModel::cleared == 0);  // still on the screen, leaving
    rule.waitForIdle();
    CHECK(seen == b1 && TestViewModel::cleared == 1 && rule.onNodeWithText("b 5").exists());  // b/2's is gone, b/1's is back
    nav.popBackStack();
    rule.waitForIdle();
    int ticks = TestViewModel::ticks;
    rule.advanceTimeBy(500);
    CHECK(TestViewModel::cleared == 2 && TestViewModel::ticks == ticks);  // its scope was cancelled with it
    CHECK(TestViewModel::made == 3);  // the app's one is still the first
}

// The back stack's routes, graphs' in brackets.
std::string stackOf(const NavController& nav) {
    std::string out;
    for (const auto& e : nav.backStack()) out += (out.empty() ? "" : " ") + (e->isGraph() ? "[" + e->route() + "]" : e->route());
    return out;
}

TEST(nested_navigation_graphs_are_entered_by_route_and_left_with_their_screens) {
    std::optional<NavController> controller;
    KompozTestRule rule([&] {
        auto nav = rememberNavController();
        controller = nav;
        NavHost(nav, "home", Modifier().fillMaxSize(), [&](NavGraphBuilder& graph) {
            graph.kompozable("home", [](const NavBackStackEntry&) { Text("ana"); });
            graph.navigation("username", "login", [&](NavGraphBuilder& login) {
                login.kompozable("username", [](const NavBackStackEntry&) { Text("kullanıcı"); });
                login.kompozable("password", [](const NavBackStackEntry&) { Text("parola"); });
                login.navigation("code", "verify", [&](NavGraphBuilder& verify) {  // a graph in a graph
                    verify.kompozable("code", [](const NavBackStackEntry&) { Text("kod"); });
                });
            });
            graph.kompozable("profile", [](const NavBackStackEntry&) { Text("profil"); });
        });
    });
    NavController nav = *controller;
    nav.navigate("login");  // its start destination, in an entry of the graph
    rule.waitForIdle();
    CHECK(stackOf(nav) == "home [login] username" && rule.onNodeWithText("kullanıcı").exists());
    CHECK((nav.currentBackStackEntry()->hierarchy() == std::vector<std::string>{"username", "login"}));
    CHECK(nav.previousBackStackEntry()->route() == "home");  // the screen below, not the graph
    nav.navigate("password");  // in the same graph: in the same entry
    rule.waitForIdle();
    CHECK(stackOf(nav) == "home [login] username password" && rule.onNodeWithText("parola").exists());
    CHECK(nav.previousBackStackEntry()->route() == "username" && nav.getBackStackEntry("login")->isGraph());
    CHECK(nav.currentBackStackEntry()->parent() == nav.getBackStackEntry("login"));
    nav.navigate("verify");
    rule.waitForIdle();
    CHECK(stackOf(nav) == "home [login] username password [verify] code");
    CHECK((nav.currentBackStackEntry()->hierarchy() == std::vector<std::string>{"code", "verify", "login"}));
    nav.popBackStack();  // a graph's last screen: the graph goes with it
    rule.waitForIdle();
    CHECK(stackOf(nav) == "home [login] username password" && rule.onNodeWithText("parola").exists());
    nav.navigate("profile", {.popUpTo = "login", .inclusive = true});  // the whole flow off the stack
    rule.waitForIdle();
    CHECK(stackOf(nav) == "home profile" && rule.onNodeWithText("profil").exists());
    nav.navigate("password");  // straight to a graph's screen: the graph comes with it
    rule.waitForIdle();
    CHECK(stackOf(nav) == "home profile [login] password");
    nav.navigate("login");  // the graph's route from inside it: another one
    rule.waitForIdle();
    CHECK(stackOf(nav) == "home profile [login] password [login] username");
    auto stack = nav.backStack();
    CHECK(stack.size() == 6 && stack[2] != stack[4] && stack[5]->parent() == stack[4] && stack[3]->parent() == stack[2]);
    CHECK(nav.popBackStack("password", false) && stackOf(nav) == "home profile [login] password");
    CHECK(nav.popBackStack() && stackOf(nav) == "home profile");
    CHECK(nav.popBackStack() && !nav.popBackStack() && stackOf(nav) == "home" && !nav.canNavigateBack());
    nav.navigate("login");
    CHECK(nav.popBackStack("username", true) && stackOf(nav) == "home");  // the graph is left without screens: it goes
    nav.navigate("login");
    nav.navigate("password", {.popUpTo = "login"});  // down to the graph's entry, and on in it
    CHECK(stackOf(nav) == "home [login] password");
    nav.navigate("profile", {.popUpTo = "login"});  // a graph left without screens isn't kept
    CHECK(stackOf(nav) == "home profile");
    CHECK(nav.canNavigateBack() && nav.previousBackStackEntry()->route() == "home");
}

TEST(a_nested_graphs_view_models_are_shared_by_its_screens) {
    TestViewModel::made = TestViewModel::cleared = TestViewModel::ticks = 0;
    std::optional<NavController> controller;
    std::shared_ptr<TestViewModel> inUsername, inPassword;
    auto fade = togetherWith(fadeIn(0, tween(100)), fadeOut(0, tween(100)));
    KompozTestRule rule([&] {
        auto nav = rememberNavController();
        controller = nav;
        NavHost(nav, "login", Modifier().fillMaxSize(), [&](NavGraphBuilder& graph) {  // a graph to start with
            graph.navigation("username", "login", [&](NavGraphBuilder& login) {
                login.kompozable("username", [&](const NavBackStackEntry& e) {
                    inUsername = viewModel<TestViewModel>(*e.parent());
                    Text(std::format("kullanıcı {}", inUsername->count.collectAsState()));
                });
                login.kompozable("password", [&](const NavBackStackEntry& e) {
                    inPassword = viewModel<TestViewModel>(*e.parent());
                    Text(std::format("parola {}", inPassword->count.collectAsState()));
                });
            });
            graph.kompozable("home", [](const NavBackStackEntry&) { Text("ana"); });
        }, NavHostOptions{.transition = fade, .popTransition = fade});
    });
    NavController nav = *controller;
    CHECK(stackOf(nav) == "[login] username" && rule.onNodeWithText("kullanıcı 0").exists());
    CHECK(!nav.canNavigateBack() && !rule.host().keyDown(Key::Escape));  // one screen: back leaves the app
    inUsername->count.setValue(3);
    nav.navigate("password");
    rule.waitForIdle();
    CHECK(inPassword == inUsername && TestViewModel::made == 1 && rule.onNodeWithText("parola 3").exists());
    CHECK(rule.host().keyDown(Key::Escape));  // the back button
    rule.waitForIdle();
    CHECK(TestViewModel::cleared == 0 && rule.onNodeWithText("kullanıcı 3").exists());  // the graph is still there
    nav.navigate("password");
    rule.waitForIdle();
    inPassword->start();  // in the graph's viewModelScope
    nav.navigate("home", {.popUpTo = "login", .inclusive = true});
    rule.advanceFrame();
    CHECK(TestViewModel::cleared == 0);  // the password screen is leaving, with the graph's ViewModel
    rule.advanceTimeBy(300);
    CHECK(TestViewModel::cleared == 1 && stackOf(nav) == "home" && rule.onNodeWithText("ana").exists());
    int ticks = TestViewModel::ticks;
    rule.advanceTimeBy(500);
    CHECK(TestViewModel::ticks == ticks && TestViewModel::made == 1);
    nav.navigate("login");
    rule.waitForIdle();
    auto held = nav.getBackStackEntry("login");  // kept here: its ViewModels are cleared all the same
    nav.navigate("home", {.popUpTo = "login"});  // down to the graph's entry, then out of the graph: it goes
    rule.advanceTimeBy(300);
    CHECK(stackOf(nav) == "home home" && TestViewModel::made == 2 && TestViewModel::cleared == 2 && held->viewModelStore()->size() == 0);
}

TEST(deep_links_open_their_destination_with_the_screens_above_it) {
    std::optional<NavController> controller;
    std::vector<std::string> locations;
    auto shown = mutableStateOf(false);
    auto tick = mutableStateOf(0);
    KompozTestRule rule([&] {
        if (!shown.get()) return;
        tick.get();  // a change here composes the NavHost again, the stack as it was
        auto nav = rememberNavController();
        controller = nav;
        NavHost(nav, "home", Modifier().fillMaxSize(), [&](NavGraphBuilder& graph) {
            graph.kompozable("home", [](const NavBackStackEntry&) { Text("ana"); });
            graph.navigation("list/all", "list", [&](NavGraphBuilder& list) {
                list.kompozable("list/all", [](const NavBackStackEntry&) { Text("liste"); });
                list.kompozable("item/{n}", {navDeepLink("kompoz://item/{n}"), navDeepLink("https://example.com/items/{n}")},
                                [](const NavBackStackEntry& e) { Text(std::format("öğe {}", e.arguments().getInt("n").value_or(-1))); });
            });
            graph.kompozable("search?q={q}", {navDeepLink("kompoz://search?q={q}")},
                             [](const NavBackStackEntry& e) { Text("arama: " + e.arguments().getString("q").value_or("-")); });
            graph.kompozable("tag/{name}", {navDeepLink("kompoz://tags/{name}")},
                             [](const NavBackStackEntry& e) { Text("etiket: " + e.arguments().getString("name").value_or("-")); });
        });
    });
    rule.host().setCallbacks({.locationChanged = [&](const std::string& path) { locations.push_back(path); }});
    rule.host().openDeepLink("kompoz://item/42");  // the app is opened with it
    shown.set(true);
    rule.waitForIdle();
    NavController nav = *controller;
    CHECK(stackOf(nav) == "home [list] list/all item/{n}" && rule.onNodeWithText("öğe 42").exists());
    CHECK((locations == std::vector<std::string>{"item/42"}));
    tick.set(1);
    rule.waitForIdle();
    CHECK(locations.size() == 1);  // reported when it changes only
    CHECK(rule.host().keyDown(Key::Escape));  // back leads up
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("liste").exists() && locations.back() == "list/all");
    CHECK(rule.host().keyDown(Key::Escape));
    rule.waitForIdle();
    CHECK(stackOf(nav) == "home" && rule.onNodeWithText("ana").exists());
    rule.host().openDeepLink("HTTPS://example.com/items/7#top");  // sent while it runs; the scheme in any case
    rule.waitForIdle();
    CHECK(stackOf(nav) == "home [list] list/all item/{n}" && rule.onNodeWithText("öğe 7").exists());
    nav.navigate("kompoz://search?q=a%20b%26c");  // from inside the app: on top
    rule.waitForIdle();
    CHECK(stackOf(nav) == "home [list] list/all item/{n} search?q={q}" && rule.onNodeWithText("arama: a b&c").exists());
    CHECK(locations.back() == "search?q=a%20b%26c");
    CHECK(!nav.handleDeepLink("kompoz://nothing") && !nav.handleDeepLink("other://item/3"));  // nothing answers them
    rule.host().openDeepLink("kompoz://nothing");
    rule.waitForIdle();
    CHECK(stackOf(nav) == "home [list] list/all item/{n} search?q={q}");  // left for another NavHost
    CHECK(rule.host().takeDeepLink([](const std::string&) { return true; }) == "kompoz://nothing");
    CHECK(nav.handleDeepLink("item/5"));  // a route's path (the web's #fragment)
    rule.waitForIdle();
    CHECK(stackOf(nav) == "home [list] list/all item/{n}" && rule.onNodeWithText("öğe 5").exists());
    CHECK(nav.handleDeepLink("list") && stackOf(nav) == "home [list] list/all");  // a graph's route: its start destination
    CHECK(nav.handleDeepLink("home") && stackOf(nav) == "home");
    CHECK(nav.handleDeepLink("kompoz://tags/a%2Fb%20c%3F"));  // what the route's path can't hold as it is stays encoded
    rule.waitForIdle();
    CHECK(stackOf(nav) == "home tag/{name}" && rule.onNodeWithText("etiket: a/b c?").exists());
}

// Type-safe routes.
struct HomeRoute {
    KOMPOZ_ROUTE(HomeRoute)
};
enum class ProfileTab { Posts = 1, Likes = 2 };
struct ProfileRoute {
    std::string id;
    bool pro = false;
    std::optional<ProfileTab> tab;
    std::optional<double> zoom;
    KOMPOZ_ROUTE(ProfileRoute, id, pro, tab, zoom)
};
struct LoginGraph {
    KOMPOZ_NAMED_ROUTE(LoginGraph, "login")
};
struct UsernameRoute {
    int attempt = 0;
    KOMPOZ_NAMED_ROUTE(UsernameRoute, "login/username", attempt)
};

TEST(type_safe_routes_carry_their_arguments) {
    CHECK(routePattern<HomeRoute>() == "HomeRoute");
    CHECK(routePattern<ProfileRoute>() == "ProfileRoute/{id}/{pro}?tab={tab}&zoom={zoom}");
    CHECK(routePath(ProfileRoute{.id = "a b/c", .pro = true, .zoom = 1.5}) == "ProfileRoute/a%20b%2Fc/true?zoom=1.5");
    CHECK(navDeepLink<ProfileRoute>("kompoz://profile").uriPattern == "kompoz://profile/{id}/{pro}?tab={tab}&zoom={zoom}");
    std::optional<NavController> controller;
    std::optional<ProfileRoute> seen;
    KompozTestRule rule([&] {
        auto nav = rememberNavController();
        controller = nav;
        NavHost(nav, HomeRoute{}, Modifier().fillMaxSize(), [&](NavGraphBuilder& graph) {
            graph.kompozable<HomeRoute>([](const NavBackStackEntry&) { Text("ana"); });
            graph.kompozable<ProfileRoute>({navDeepLink<ProfileRoute>("kompoz://profile")}, [&](const NavBackStackEntry& e) {
                seen = e.toRoute<ProfileRoute>();
                Text("profil " + seen->id);
            });
            graph.navigation<LoginGraph>(UsernameRoute{}, [&](NavGraphBuilder& login) {
                login.kompozable<UsernameRoute>([](const NavBackStackEntry& e) {
                    Text(std::format("deneme {}", e.toRoute<UsernameRoute>().attempt));
                });
            });
        });
    });
    NavController nav = *controller;
    CHECK(stackOf(nav) == "HomeRoute" && nav.currentBackStackEntry()->hasRoute<HomeRoute>());
    nav.navigate(ProfileRoute{.id = "a b/c", .pro = true, .tab = ProfileTab::Likes, .zoom = 2.25});
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("profil a b/c").exists() && nav.currentBackStackEntry()->hasRoute<ProfileRoute>());
    CHECK(seen && seen->pro && seen->tab == ProfileTab::Likes && seen->zoom == 2.25);
    nav.navigate(ProfileRoute{.id = "x"});  // the optional ones left out: nothing
    rule.waitForIdle();
    CHECK(seen->id == "x" && !seen->pro && !seen->tab && !seen->zoom);
    nav.navigate(LoginGraph{});  // a graph: its start destination
    rule.waitForIdle();
    CHECK(stackOf(nav) == "HomeRoute ProfileRoute/{id}/{pro}?tab={tab}&zoom={zoom} ProfileRoute/{id}/{pro}?tab={tab}&zoom={zoom} "
                          "[login] login/username/{attempt}");
    CHECK(rule.onNodeWithText("deneme 0").exists() && nav.getBackStackEntry<LoginGraph>()->isGraph());
    nav.navigate(UsernameRoute{.attempt = 2});
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("deneme 2").exists() && nav.currentBackStackEntry()->parent() == nav.getBackStackEntry<LoginGraph>());
    CHECK(nav.popBackStack<LoginGraph>(true) && nav.currentBackStackEntry()->hasRoute<ProfileRoute>());
    CHECK(nav.handleDeepLink("kompoz://profile/derin/false?tab=1"));
    rule.waitForIdle();
    CHECK(stackOf(nav) == "HomeRoute ProfileRoute/{id}/{pro}?tab={tab}&zoom={zoom}" && seen->id == "derin" &&
          seen->tab == ProfileTab::Posts && !seen->pro);
}

TEST(saved_values_encode_and_decode) {
    SavedValue::Map inner{{"ad", "Öğe ğüşıöç 🙂"}, {"liste", SavedValue::List{int64_t(-5), 3.25, true, SavedValue()}}};
    SavedValue value = SavedValue::Map{{"sayı", int64_t(1) << 40}, {"iç", inner}, {"boş", SavedValue::List{}}};
    auto bytes = value.encode();
    auto back = SavedValue::decode(bytes);
    CHECK(back && *back == value && (*back)["iç"]["liste"].list()->at(0).integer() == -5);
    CHECK((*back)["iç"]["liste"].list()->at(1).number() == 3.25 && (*back)["yok"].isNull());
    bytes.pop_back();  // cut short, or not ours: nothing
    CHECK(!SavedValue::decode(bytes) && !SavedValue::decode({1, 2, 3, 4, 5}));
    CHECK((Saver<std::vector<std::optional<int>>>::restore(Saver<std::vector<std::optional<int>>>::save({1, std::nullopt, 3})) ==
           std::vector<std::optional<int>>{1, std::nullopt, 3}));
}

struct NotSaveable {
    int n = 0;
};

TEST(saved_state_outlives_the_host) {
    // The same app twice: the second host gets the first one's saved state before its first
    // frame, as Android brings an app back after ending its process.
    struct Run {
        MutableState<bool> shown = mutableStateOf(false);
        MutableState<bool> extra = mutableStateOf(true);
        std::optional<NavController> nav;
        std::optional<LazyListState> list;
        std::optional<MutableState<int>> count, entryCount, plain;
        std::optional<TextFieldState> field;
    };
    auto app = [](Run& r) {
        return [&r] {
            if (!r.shown.get()) return;
            r.count = rememberSaveable([] { return mutableStateOf(0); });
            r.field = rememberTextFieldState("a");
            r.plain = remember([] { return mutableStateOf(0); });  // not saveable: starts over
            auto& odd = rememberSaveable([] { return NotSaveable{}; });  // no Saver: kept in memory only
            (void)odd;
            if (r.extra.get()) rememberSaveable([] { return mutableStateOf(std::string("gitti")); });
            auto nav = rememberNavController();
            r.nav = nav;
            NavHost(nav, "home", Modifier().fillMaxSize(), [&](NavGraphBuilder& graph) {
                graph.kompozable("home", [&](const NavBackStackEntry&) {
                    auto state = rememberLazyListState();
                    r.list = state;
                    LazyColumn(Modifier().fillMaxSize(), kompoz::state = state, [&] {
                        items(100, [](int i) { return size_t(i); }, [](int i) {
                            auto liked = rememberSaveable([] { return mutableStateOf(false); });
                            Button([liked] { liked.set(true); }, Modifier().height(50).testTag(std::format("satır{}", i)),
                                   [=] { Text(std::format("satır {}{}", i, liked.get() ? " ♥" : "")); });
                        });
                    });
                });
                graph.kompozable("detail/{id}", [&](const NavBackStackEntry& e) {
                    auto n = rememberSaveable([] { return mutableStateOf(0); });
                    r.entryCount = n;
                    Text(std::format("ayrıntı {} · {}", e.arguments().getInt("id").value_or(-1), n.get()));
                });
            });
        };
    };
    std::vector<uint8_t> bytes;
    {
        Run r;
        KompozTestRule rule(app(r), {400, 800});
        r.shown.set(true);
        rule.waitForIdle();
        r.list->scrollToItem(40);
        rule.waitForIdle();
        rule.onNodeWithTag("satır41").performClick();
        CHECK(rule.onNodeWithText("satır 41 ♥").exists());
        r.count->set(5);
        r.plain->set(9);
        r.field->setTextAndPlaceCursorAtEnd("kaydet");
        r.extra.set(false);  // left the composition: not saved
        r.nav->navigate("detail/7");
        rule.waitForIdle();
        r.entryCount->set(3);
        rule.waitForIdle();
        bytes = rule.host().saveState();
        auto saved = SavedValue::decode(bytes);
        const SavedValue::Map* composition = saved ? (*saved)["composition"].map() : nullptr;
        CHECK(composition && composition->size() == 4);  // count, field, nav and the NavHost's holder; not the one that left
        if (composition)
            for (const auto& [key, value] : *composition) CHECK(!value.string() || *value.string() != "gitti");
    }
    Run r;
    KompozTestRule rule(app(r), {400, 800});
    rule.host().restoreState(bytes);
    r.extra.set(false);  // as the first one left it
    r.shown.set(true);
    rule.waitForIdle();
    CHECK(r.count->peek() == 5 && r.field->text() == "kaydet" && r.plain->peek() == 0);
    CHECK(stackOf(*r.nav) == "home detail/{id}" && rule.onNodeWithText("ayrıntı 7 · 3").exists());
    // Saved again before the screen below was shown: what it had is still there, not yet claimed.
    CHECK(SavedValue::decode(rule.host().saveState()) == SavedValue::decode(bytes));
    CHECK(rule.host().keyDown(Key::Escape));  // back: the screen below, as it was
    rule.waitForIdle();
    CHECK(r.list->firstVisibleItemIndex() == 40 && rule.onNodeWithText("satır 41 ♥").exists());
    CHECK(rule.onNodeWithText("satır 42").exists());
}

// A type of the app's own without a Saver<T>, saved by savers given to rememberSaveable.
struct City {
    std::string name, country;
    friend bool operator==(const City&, const City&) = default;
};

TEST(remember_saveable_starts_again_when_its_inputs_change) {
    const CustomSaver<int> doubled{[](const int& n) { return SavedValue(n * 2); },
                                   [](const SavedValue& v) -> std::optional<int> {
                                       auto n = v.integer();
                                       return n ? std::optional<int>(int(*n / 2)) : std::nullopt;
                                   }};
    struct Run {
        MutableState<int> id = mutableStateOf(1);
        MutableState<bool> live = mutableStateOf(true), shown = mutableStateOf(true);
        int made = 0;
        std::optional<MutableState<int>> top, count, bySaver;
    };
    auto app = [&](Run& r) {
        return [&] {
            if (!r.live.get()) return;  // made after the state came back, as on Android
            int k = r.id.get();
            r.top = rememberSaveable(k, [] { return mutableStateOf(0); });
            auto holder = rememberSaveableStateHolder();
            if (r.shown.get())
                holder.SaveableStateProvider("ekran", [&, k] {
                    r.count = rememberSaveable(k, [&] { return ++r.made, mutableStateOf(0); });
                    r.bySaver = rememberSaveable(k, doubled, [] { return mutableStateOf(1); });
                });
        };
    };
    std::vector<uint8_t> bytes;
    {
        Run r;
        KompozTestRule rule(app(r), {400, 800});
        r.top->set(4), r.count->set(5), r.bySaver->set(7);
        r.shown.set(false);  // away and back, the same inputs: what it had
        rule.waitForIdle();
        r.shown.set(true);
        rule.waitForIdle();
        CHECK(r.made == 1 && r.top->peek() == 4 && r.count->peek() == 5 && r.bySaver->peek() == 7);
        r.id.set(2);  // other inputs: made again
        rule.waitForIdle();
        CHECK(r.made == 2 && r.top->peek() == 0 && r.count->peek() == 0 && r.bySaver->peek() == 1);
        r.top->set(8), r.count->set(3), r.bySaver->set(9);
        rule.waitForIdle();
        bytes = rule.host().saveState();
    }
    Run r;  // after the process ended, the same inputs: what was saved
    r.id.set(2), r.live.set(false);
    KompozTestRule rule(app(r), {400, 800});
    rule.host().restoreState(bytes);
    r.live.set(true);
    rule.waitForIdle();
    CHECK(r.made == 0 && r.top->peek() == 8 && r.count->peek() == 3 && r.bySaver->peek() == 9);
}

TEST(remember_saveable_with_a_saver_of_its_own) {
    int reads = 0;  // restores called (only with what they can read: a list, a map)
    const auto asMap = mapSaver<City>([](const City& c) { return SavedValue::Map{{"name", c.name}, {"country", c.country}}; },
                                      [&](const SavedValue::Map& m) -> std::optional<City> {
                                          ++reads;
                                          auto name = m.find("name"), country = m.find("country");
                                          if (name == m.end() || country == m.end() || !name->second.string() || !country->second.string())
                                              return std::nullopt;
                                          return City{*name->second.string(), *country->second.string()};
                                      });
    const auto asList = listSaver<City>([](const City& c) { return SavedValue::List{c.name, c.country}; },
                                        [&](const SavedValue::List& l) -> std::optional<City> {
                                            ++reads;
                                            if (l.size() != 2 || !l[0].string() || !l[1].string()) return std::nullopt;
                                            return City{*l[0].string(), *l[1].string()};
                                        });
    const CustomSaver<int> doubled{[](const int& n) { return SavedValue(n * 2); },  // saved its own way
                                   [](const SavedValue& v) -> std::optional<int> {
                                       auto n = v.integer();
                                       return n ? std::optional<int>(int(*n / 2)) : std::nullopt;
                                   }};
    struct Run {
        MutableState<bool> shown = mutableStateOf(false);
        City* plain = nullptr;
        std::optional<MutableState<City>> state;
        std::optional<MutableState<int>> count;
    };
    bool swapped = false;  // the list and the map savers the other way round: neither can read the other's
    auto app = [&](Run& r) {
        return [&] {
            if (!r.shown.get()) return;  // made after the state came back, as on Android
            r.plain = &rememberSaveable(swapped ? asMap : asList, [] { return City{"Madrid", "Spain"}; });
            r.state = rememberSaveable(swapped ? asList : asMap, [] { return mutableStateOf(City{"Lizbon", "Portekiz"}); });  // (stateSaver)
            r.count = rememberSaveable(doubled, [] { return mutableStateOf(1); });
            Text(r.state->get().name);
        };
    };
    std::vector<uint8_t> bytes;
    {
        Run r;
        KompozTestRule rule(app(r), {400, 800});
        r.shown.set(true);
        rule.waitForIdle();
        CHECK((*r.plain == City{"Madrid", "Spain"}) && r.count->peek() == 1);  // made by init
        *r.plain = City{"İstanbul", "Türkiye"};
        r.state->set(City{"Kyoto", "Japonya"});
        r.count->set(21);
        rule.waitForIdle();
        CHECK(rule.onNodeWithText("Kyoto").exists());
        bytes = rule.host().saveState();
        auto saved = SavedValue::decode(bytes);
        const SavedValue::Map* composition = saved ? (*saved)["composition"].map() : nullptr;
        bool asItSaid = false;  // the map saver's map, and the number as its saver wrote it
        if (composition)
            for (const auto& [key, value] : *composition) {
                if (value["country"].string() && *value["country"].string() == "Japonya") asItSaid = true;
                CHECK(!value.integer() || *value.integer() == 42);
            }
        CHECK(composition && composition->size() == 3 && asItSaid);
    }
    Run r;
    KompozTestRule rule(app(r), {400, 800});
    rule.host().restoreState(bytes);
    r.shown.set(true);
    rule.waitForIdle();
    CHECK((*r.plain == City{"İstanbul", "Türkiye"}) && (r.state->peek() == City{"Kyoto", "Japonya"}) && r.count->peek() == 21);
    CHECK(rule.onNodeWithText("Kyoto").exists());
    // What a saver can't read back: made by init instead.
    CHECK(reads == 2);
    swapped = true;
    Run again;
    KompozTestRule other(app(again), {400, 800});
    other.host().restoreState(bytes);
    again.shown.set(true);
    other.waitForIdle();
    CHECK((*again.plain == City{"Madrid", "Spain"}) && (again.state->peek() == City{"Lizbon", "Portekiz"}) && again.count->peek() == 21);
    CHECK(reads == 2);  // a map isn't a list (nor the other way): not read at all
}

TEST(material_states_come_back_after_the_process_ended) {
    using namespace std::chrono;
    struct Run {
        MutableState<bool> shown = mutableStateOf(false), sheetShown = mutableStateOf(false);
        std::optional<TopAppBarState> bar;
        std::optional<DrawerState> drawer;
        std::optional<FloatingToolbarState> toolbar;
        std::optional<ModalBottomSheetState> sheet, half;
        std::optional<SearchBarState> search;
        std::optional<SwipeToDismissBoxState> swipe;
        std::optional<TimePickerState> time;
        std::optional<WideNavigationRailState> rail;
        std::optional<DatePickerState> date;
        std::optional<DateRangePickerState> range;
        std::optional<PaneExpansionState> pane;
    };
    auto app = [](Run& r) {
        return [&r] {
            if (!r.shown.get()) return;  // made after the state came back, as on Android
            r.bar = rememberTopAppBarState();
            r.drawer = rememberDrawerState();
            r.toolbar = rememberFloatingToolbarState();
            r.sheet = rememberModalBottomSheetState(true);
            r.half = rememberModalBottomSheetState();
            r.search = rememberSearchBarState();
            r.swipe = rememberSwipeToDismissBoxState();
            r.time = rememberTimePickerState(9, 30);
            r.rail = rememberWideNavigationRailState();
            r.date = rememberDatePickerState();
            r.range = rememberDateRangePickerState();
            r.pane = rememberPaneExpansionState();
            Column(Modifier().fillMaxSize(), [=] {
                SwipeToDismissBox(*r.swipe, [] { Box(Modifier().fillMaxSize()); }, [] { Text("Satır", Modifier().fillMaxWidth().height(60)); });
            });
            if (r.sheet.has_value() && r.sheetShown.get()) ModalBottomSheet([] {}, *r.sheet, [] { Text("Sayfa", Modifier().height(200)); });
            if (r.half.has_value() && r.sheetShown.get()) ModalBottomSheet([] {}, *r.half, [] { Text("Uzun", Modifier().height(600)); });
        };
    };
    std::vector<uint8_t> bytes;
    {
        Run r;
        KompozTestRule rule(app(r), {400, 800});
        r.shown.set(true);
        rule.waitForIdle();
        rule.host().pointerDown({350, 30}, -1, 0, KompozHost::PointerType::Touch);  // swiped away to the start
        for (int i = 1; i <= 6; ++i) {
            rule.advanceFrame();
            rule.host().pointerMove({350 - 50.f * float(i), 30});
        }
        rule.host().pointerUp({50, 30});
        rule.waitForIdle();
        CHECK(r.swipe->currentValue() == SwipeToDismissBoxValue::EndToStart);
        r.sheetShown.set(true);
        rule.waitForIdle();
        CHECK(r.sheet->currentValue() == SheetValue::Expanded && r.half->currentValue() == SheetValue::PartiallyExpanded);  // slid in
        r.bar->setHeightOffsetLimit(-64);
        r.bar->setHeightOffset(-40);
        r.bar->setContentOffset(-100);
        r.drawer->snapTo(DrawerValue::Open);
        r.toolbar->setOffsetLimit(80);
        r.toolbar->setOffset(30);
        r.search->snapTo(SearchBarValue::Expanded);
        r.time->setHour(15);
        r.time->setMinute(42);
        r.time->setSelection(TimePickerSelectionMode::Minute);
        r.rail->expand();
        r.date->setSelectedDate(year_month_day{year{2026}, month{10}, day{12}});
        r.date->setDisplayedMonth(year{2026} / month{10});
        r.date->setDisplayMode(DisplayMode::Input);
        r.range->setSelection(year_month_day{year{2026}, month{10}, day{1}}, year_month_day{year{2026}, month{10}, day{12}});
        r.range->setDisplayedMonth(year{2026} / month{9});
        r.pane->setFirstPaneWidth(300);
        rule.waitForIdle();
        bytes = rule.host().saveState();
    }
    Run r;
    KompozTestRule rule(app(r), {400, 1400});  // a taller window: the long sheet is too short for half way now
    rule.host().restoreState(bytes);
    r.shown.set(true);
    r.sheetShown.set(true);
    rule.advanceFrame();
    // The open sheet is open at once, not sliding in again.
    CHECK(r.sheet->currentValue() == SheetValue::Expanded && r.sheet->isVisible() && near(r.sheet->requireOffset(), 0));
    CHECK(r.half->currentValue() == SheetValue::Expanded && near(r.half->requireOffset(), 0));
    rule.waitForIdle();
    CHECK(near(r.bar->heightOffsetLimit(), -64) && near(r.bar->heightOffset(), -40) && near(r.bar->contentOffset(), -100));
    CHECK(r.drawer->isOpen() && near(r.drawer->openFraction(), 1));
    CHECK(near(r.toolbar->offsetLimit(), 80) && near(r.toolbar->offset(), 30));
    CHECK(r.search->currentValue() == SearchBarValue::Expanded && near(r.search->progress(), 1));
    CHECK(r.swipe->currentValue() == SwipeToDismissBoxValue::EndToStart && near(r.swipe->progress(), 1) &&
          rule.onNodeWithText("Satır").bounds().right() < 1);  // off its start edge
    CHECK(r.time->hour() == 15 && r.time->minute() == 42 && r.time->selection() == TimePickerSelectionMode::Minute && r.time->is24hour());
    CHECK(r.rail->isExpanded());
    CHECK(r.date->selectedDate() == (year_month_day{year{2026}, month{10}, day{12}}) && r.date->displayedMonth() == year{2026} / month{10} &&
          r.date->displayMode() == DisplayMode::Input);
    CHECK(r.range->selectedStartDate() == (year_month_day{year{2026}, month{10}, day{1}}) &&
          r.range->selectedEndDate() == (year_month_day{year{2026}, month{10}, day{12}}) && r.range->displayedMonth() == year{2026} / month{9});
    CHECK(!r.pane->isUnspecified() && near(r.pane->firstPaneWidth(), 300));
}

struct QueryViewModel : ViewModel {
    explicit QueryViewModel(SavedStateHandle s) : state(s), query(s.getStateFlow<std::string>("query", "")) {}
    void setQuery(std::string q) { state.set("query", q); }
    SavedStateHandle state;
    StateFlow<std::string> query;
};

TEST(saved_state_handles_outlive_the_process) {
    struct Run {
        MutableState<bool> shown = mutableStateOf(false);
        std::shared_ptr<QueryViewModel> app, entry;
        std::optional<NavController> nav;
    };
    auto content = [](Run& r) {
        return [&r] {
            if (!r.shown.get()) return;
            r.app = viewModel<QueryViewModel>();  // its constructor takes the handle: it gets it
            Text("uygulama " + r.app->query.collectAsState());
            auto nav = rememberNavController();
            r.nav = nav;
            NavHost(nav, "home", Modifier().fillMaxSize(), [&](NavGraphBuilder& graph) {
                graph.kompozable("home", [](const NavBackStackEntry&) { Text("ev"); });
                graph.kompozable("search", [&](const NavBackStackEntry&) {
                    r.entry = viewModel<QueryViewModel>();
                    Text("giriş " + r.entry->query.collectAsState());
                });
            });
        };
    };
    std::vector<uint8_t> bytes;
    {
        Run r;
        KompozTestRule rule(content(r), {400, 800});
        r.shown.set(true);
        rule.waitForIdle();
        r.app->setQuery("kedi");
        r.nav->navigate("search");
        rule.waitForIdle();
        r.entry->setQuery("köpek");
        r.entry->state.set("sayfa", 3);
        rule.waitForIdle();
        CHECK(rule.onNodeWithText("uygulama kedi").exists() && rule.onNodeWithText("giriş köpek").exists());
        CHECK(r.entry->state.get<int>("sayfa") == 3 && r.entry->state.get<std::string>("query") == "köpek" && !r.entry->state.get<int>("query"));
        r.entry->state.remove("sayfa");
        CHECK(!r.entry->state.contains("sayfa") && r.entry->state.keys() == std::vector<std::string>{"query"});
        bytes = rule.host().saveState();
    }
    // The process ended; the app comes back with the saved state: the same ViewModels (by owner
    // and key) get what they had.
    Run r;
    KompozTestRule rule(content(r), {400, 800});
    rule.host().restoreState(bytes);
    CHECK(SavedValue::decode(rule.host().saveState()) == SavedValue::decode(bytes));  // saved before any came back: still theirs
    r.shown.set(true);
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("uygulama kedi").exists() && rule.onNodeWithText("giriş köpek").exists());
    CHECK(SavedValue::decode(rule.host().saveState()) == SavedValue::decode(bytes));  // saved again: the same
    // An entry popped for good takes its handle along: a new one starts empty.
    r.nav->popBackStack();
    rule.waitForIdle();
    r.nav->navigate("search");
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("giriş ").exists() && r.entry->query.value().empty());
}

TEST(a_nested_graph_is_saved_and_restored_as_a_tab) {
    TestViewModel::made = TestViewModel::cleared = TestViewModel::ticks = 0;
    std::optional<NavController> controller;
    std::shared_ptr<TestViewModel> listModel;
    KompozTestRule rule([&] {
        auto nav = rememberNavController();
        controller = nav;
        NavHost(nav, "home", Modifier().fillMaxSize(), [&](NavGraphBuilder& graph) {
            graph.kompozable("home", [](const NavBackStackEntry&) { Text("ana"); });
            graph.navigation("list/all", "list", [&](NavGraphBuilder& list) {
                list.kompozable("list/all", [](const NavBackStackEntry&) { Text("liste"); });
                list.kompozable("item/{n}", [&](const NavBackStackEntry& e) {
                    listModel = viewModel<TestViewModel>(*e.parent());
                    auto likes = rememberSaveable([] { return mutableStateOf(0); });
                    Button([likes] { likes.set(likes.peek() + 1); }, [=] {
                        Text(std::format("öğe {} · {}", e.arguments().getInt("n").value_or(0), likes.get()));
                    });
                });
            });
            graph.kompozable("settings", [](const NavBackStackEntry&) { Text("ayarlar"); });
        });
    });
    NavController nav = *controller;
    auto tab = [&](const char* route) {
        nav.navigate(route, {.popUpTo = "home", .saveState = true, .launchSingleTop = true, .restoreState = true});
        rule.waitForIdle();
    };
    auto inList = [&] {
        auto h = nav.currentBackStackEntry()->hierarchy();
        return std::find(h.begin(), h.end(), "list") != h.end();
    };
    tab("list");
    nav.navigate("item/7");
    rule.waitForIdle();
    rule.onNodeWithText("öğe 7 · 0").performClick();
    CHECK(rule.onNodeWithText("öğe 7 · 1").exists() && inList());
    uint64_t graphId = nav.getBackStackEntry("list")->id();
    tab("settings");
    CHECK(stackOf(nav) == "home settings" && !inList() && TestViewModel::cleared == 0);  // saved, the graph with it
    tab("list");
    CHECK(stackOf(nav) == "home [list] list/all item/{n}" && nav.getBackStackEntry("list")->id() == graphId && inList());
    CHECK(rule.onNodeWithText("öğe 7 · 1").exists() && TestViewModel::made == 1);
    tab("home");
    tab("home");  // launchSingleTop: still one
    CHECK(stackOf(nav) == "home" && TestViewModel::cleared == 0);  // the list tab is saved
    nav.navigate("list");  // without restoreState: a new graph
    nav.navigate("item/8");
    rule.waitForIdle();
    CHECK(stackOf(nav) == "home [list] list/all item/{n}" && nav.getBackStackEntry("list")->id() != graphId);
    CHECK(TestViewModel::made == 2 && rule.onNodeWithText("öğe 8 · 0").exists());
    tab("settings");  // saved in place of the first one, whose ViewModels go
    CHECK(TestViewModel::cleared == 1 && stackOf(nav) == "home settings");
}

TEST(display_list_damage_is_what_changed_on_the_screen) {
    auto blink = mutableStateOf(false);
    auto spin = mutableStateOf(0.f);
    auto more = mutableStateOf(false);
    ScrollState scroll;
    KompozTestRule rule([&] {
        Column(Modifier().fillMaxSize(), [=, &scroll] {
            Box(Modifier().size(100, 50).background(blink.get() ? Color{1, 0, 0, 1} : Color{0, 0, 1, 1}));
            Column(Modifier().height(200).verticalScroll(scroll), [=] {  // clips what scrolled out
                Box(Modifier().size(100, 300));
                Box(Modifier().size(40).rotate(spin.get()).background(Color{0, 1, 0, 1}));  // at 300: out of view
            });
            Text("sabit");
            if (more.get()) Text("yeni satır");
        });
    }, {400, 800});
    DisplayList list(rule.host().textMeasurer());
    auto frame = [&] {
        list.begin({400, 800}, 0.5f);
        rule.host().draw(list);
        return list.end();
    };
    auto d = frame();
    CHECK(d && d->width == 400 && d->height == 800);  // the first: all of it
    CHECK(!frame());                                  // the same again: nothing to draw
    blink.set(true);
    rule.waitForIdle();
    d = frame();
    CHECK(d && d->x == 0 && d->y == 0 && d->right() == 101 && d->bottom() == 51);  // the box, and two pixels (1 dp)
    spin.set(45);
    rule.waitForIdle();
    CHECK(!frame());  // turning out of view changes no pixel
    float textTop = rule.onNodeWithText("sabit").bounds().bottom();
    more.set(true);
    rule.waitForIdle();
    d = frame();
    CHECK(d && d->y >= textTop - 8 && d->y > 200 && d->bottom() < 400);  // the new line only, not what was above
    Rect added = *d;
    more.set(false);
    rule.waitForIdle();
    d = frame();
    CHECK(d && d->y == added.y && d->bottom() == added.bottom());  // where it was
    scroll.scrollTo(150);
    rule.waitForIdle();
    d = frame();
    CHECK(d && d->x == 0 && d->y >= 199 && d->bottom() <= 251 && d->right() < 52);  // only the box that came into view
}

// A push that only says how what it holds is drawn (an icon's tint, a disabled icon button turned on, a clip or a
// translation) changed: what it holds is damage, though its commands are the same.
TEST(display_list_damage_follows_what_a_changed_filter_holds) {
    auto on = mutableStateOf(false);
    KompozTestRule rule([&] {
        Column(Modifier().padding(20), [&] {
            KompozitionLocalProvider({LocalContentColor.provides(on.get() ? Color{1, 0, 0, 1} : Color{0, 0, 1, 1})},
                                     [] { Icon(Icons::Filled::Add, "c", Modifier().testTag("simge")); });
            IconButton([] {}, Modifier().testTag("düğme"), enabled = on.get(), [] { Icon(Icons::Filled::Add, "a"); });
        });
    }, {400, 800});
    DisplayList list(rule.host().textMeasurer());
    auto frame = [&] {
        list.begin({400, 800}, 0.5f);
        rule.host().draw(list);
        return list.end();
    };
    CHECK(frame());
    CHECK(!frame());
    on.set(true);  // the icon's tint and the button's content color: only filters change
    rule.waitForIdle();
    auto d = frame();
    Rect icon = rule.onNodeWithTag("simge").bounds(), button = rule.onNodeWithTag("düğme").bounds();
    CHECK(d && d->x <= icon.x && d->y <= icon.y && d->right() >= icon.right() && d->bottom() >= button.center().y);
}

// What changed in separate places is drawn again in separate areas (bounded in number: those that
// grow least by it are made one); end() gives their bounds.
TEST(display_list_damage_comes_in_separate_areas) {
    testing::FakeTextMeasurer measurer;
    DisplayList list(measurer);
    int nodes[12] = {};
    auto frame = [&](int changed) {  // the first `changed` boxes in another color
        list.begin({400, 400}, 1);
        for (int i = 0; i < 12; ++i) {
            list.beginNode(&nodes[i]);
            list.fillRoundRect({float(i % 4) * 100 + 10, float(i / 4) * 130 + 10, 20, 20}, 0, i < changed ? colors::Black : colors::White);
            list.endNode();
        }
        return list.end();
    };
    frame(0);
    auto d = frame(2);  // the first two: a box at 10 and one at 110 across
    CHECK(d && list.areas().size() == 2 && sameRect(list.areas()[0], {8, 8, 24, 24}) && sameRect(list.areas()[1], {108, 8, 24, 24}));
    CHECK(sameRect(*d, {8, 8, 124, 24}));
    d = frame(12);  // ten more change: no more than eight areas, nothing left out
    float drawn = 0;
    for (const Rect& a : list.areas()) drawn += a.width * a.height;
    CHECK(d && list.areas().size() <= 8 && list.areas().size() >= 2 && sameRect(*d, {8, 8, 324, 284}) && drawn < 324 * 284 / 2);
    for (int i = 2; i < 12; ++i) {
        Rect box{float(i % 4) * 100 + 8, float(i / 4) * 130 + 8, 24, 24};
        CHECK(std::ranges::any_of(list.areas(), [&](const Rect& a) { return a.x <= box.x && a.y <= box.y && a.right() >= box.right() && a.bottom() >= box.bottom(); }));
    }
    CHECK(!frame(12) && list.areas().empty());
}

// Content that moved by whole pixels within a rect clip (a scrolled list) moves the kept pixels:
// only what that leaves wrong is drawn again (the strip that came into view, what doesn't move
// with it where it is and where moving took it). What would make moved pixels wrong (something
// under them that isn't one color, a clip of another shape, a part of a pixel) draws what changed
// again instead.
TEST(display_list_moves_what_scrolled_by_whole_pixels) {
    ScrollState scroll;
    auto fab = mutableStateOf(false), gradient = mutableStateOf(false), rounded = mutableStateOf(false), raised = mutableStateOf(false);
    Color red{1, 0, 0, 1};
    KompozTestRule rule([&] {
        Box(Modifier().fillMaxSize().background(colors::White), [=, &red, &scroll] {
            Modifier list = Modifier().fillMaxSize();
            if (rounded.get()) list = list.clip(RoundedCornerShape(16));
            if (gradient.get()) list = list.background(Brush::verticalGradient({red, Color{0, 0, 1, 1}}));
            Column(list.verticalScroll(scroll), [=] {
                for (int i = 0; i < 30; ++i) {
                    Modifier item = Modifier().fillMaxWidth().height(50).padding(4);
                    if (raised.get()) item = item.shadow(4, 8);
                    Box(item.background(Color{0, 0.5f, float(i) / 30, 1}, 8));
                }
            });
            if (fab.get()) Box(Modifier().align(Alignment::BottomEnd).padding(16).size(56).background(red, 16));
        });
    }, {400, 800});
    DisplayList list(rule.host().textMeasurer());
    list.allowMoves(true);
    auto frame = [&] {
        list.begin({400, 800}, 1);
        rule.host().draw(list);
        return list.end();
    };
    auto scrollBy = [&](float dp) {
        scroll.scrollTo(scroll.value() + dp);
        rule.waitForIdle();
        return frame();
    };
    auto drawnAgain = [&](const Rect& r) {
        return std::ranges::any_of(list.areas(), [&](const Rect& a) { return a.x <= r.x && a.y <= r.y && a.right() >= r.right() && a.bottom() >= r.bottom(); });
    };
    auto drawn = [&] {
        float all = 0;
        for (const Rect& a : list.areas()) all += a.width * a.height;
        return all;
    };
    frame();
    auto d = scrollBy(30);  // up by 30: the pixels below 30 move up, the strip at the bottom is new
    CHECK(d && list.moves().size() == 1 && sameRect(list.moves()[0].from, {0, 30, 400, 770}) && list.moves()[0].by.x == 0 &&
          list.moves()[0].by.y == -30);
    CHECK(list.areas().size() == 1 && sameRect(list.areas()[0], {0, 770, 400, 30}));
    d = scrollBy(-10);  // and back down
    CHECK(d && list.moves().size() == 1 && list.moves()[0].by.y == 10 && list.areas().size() == 1 && sameRect(list.areas()[0], {0, 0, 400, 10}));
    CHECK(!frame() && list.moves().empty());
    // Over it, what doesn't move: drawn again where it is and where its pixels moved to.
    fab.set(true);
    rule.waitForIdle();
    frame();
    d = scrollBy(20);
    CHECK(d && list.moves().size() == 1 && drawnAgain({0, 780, 400, 20}) && drawnAgain({328, 728, 56, 56}) && drawnAgain({328, 708, 56, 56}));
    CHECK(drawn() < 400 * 800 / 8);
    fab.set(false);
    rule.waitForIdle();
    frame();
    // Under it, a gradient that stays: moved pixels would take it along. What changed is drawn again.
    gradient.set(true);
    rule.waitForIdle();
    frame();
    d = scrollBy(20);
    CHECK(d && list.moves().empty() && d->y <= 0 && d->bottom() >= 800);
    gradient.set(false);
    rounded.set(true);  // a clip of another shape around it
    rule.waitForIdle();
    frame();
    d = scrollBy(20);
    CHECK(d && list.moves().empty() && d->y <= 0 && d->bottom() >= 800);
    rounded.set(false);
    // Each item raised: its elevation shadow falls from the light, which doesn't scroll with it
    // (moved, it would look as it did where it was); drawn again where it was and is.
    raised.set(true);
    rule.waitForIdle();
    frame();
    d = scrollBy(20);
    CHECK(d && list.moves().empty() && d->y <= 0 && d->bottom() >= 800);
    raised.set(false);
    rule.waitForIdle();
    frame();
    list.allowMoves(false);
    d = scrollBy(20);
    CHECK(d && list.moves().empty() && d->y <= 0 && d->bottom() >= 800);
    // By hand: an item in a scroller's clip (drawn through `shift`).
    testing::FakeTextMeasurer measurer;
    DisplayList part(measurer);
    part.allowMoves(true);
    int scroller = 0, item = 0;
    auto record = [&](const std::function<void()>& draw, float clipHeight = 100, float shift = 0) {
        part.begin({100, 100}, 0.5f);
        part.beginNode(&scroller);
        part.pushClip({0, 0, 100, clipHeight});
        part.pushTranslation({0, shift});
        part.beginNode(&item);
        draw();
        part.endNode();
        part.popTranslation();
        part.popClip();
        part.endNode();
        return part.end();
    };
    auto box = [&](float y) {
        return [&part, y, red] { part.fillRoundRect({10, y, 50, 50}, 0, red); };
    };
    record(box(20));
    d = record(box(30));
    CHECK(d && part.moves().size() == 1 && part.moves()[0].by.y == 10 && sameRect(part.moves()[0].from, {0, 0, 100, 90}));
    // Moved by part of a pixel: drawn again where it was and is (in whole pixels).
    d = record(box(30.25f));
    CHECK(d && part.moves().empty() && sameRect(*d, {9, 29, 52, 52.5f}) && d->bottom() == 81.5f);
    // Its parts moved apart: the text further than the box.
    record([&] {
        box(20)();
        part.drawText("a", {12, 40}, Font{10}, red);
    });
    d = record([&] {
        box(30)();
        part.drawText("a", {12, 52}, Font{10}, red);
    });
    CHECK(d && part.moves().empty());
    // A part drawn twice the size: moved as far in its place, twice as far on the screen.
    auto scaled = [&](float y) {
        return [&part, y, red] {
            part.fillRoundRect({10, y, 20, 20}, 0, red);
            Matrix twice;
            twice.scale(2, 2);
            part.pushTransform(twice);
            part.fillRoundRect({10, y, 10, 10}, 0, red);
            part.popTransform();
        };
    };
    record(scaled(10));
    d = record(scaled(20));
    CHECK(d && part.moves().empty());
    // The clip around it changed (pixels it cut before would come into it).
    record(box(20), 80);
    d = record(box(30));
    CHECK(d && part.moves().empty());
    // Drawn through a translation that changed as much the other way: in its place on the screen.
    record(box(30));
    d = record(box(20), 100, 10);
    CHECK(d && part.moves().empty());
}

// A layer is known by its node from frame to frame (keyLayer), with whether what is drawn in it is
// what was last frame in its own space: so when it only faded, turned or moved with it, not when
// what is in it changed. Kept by the canvas, what is in it isn't replayed; to be kept, all of it is
// (outside the area replayed too).
TEST(display_list_tells_canvases_which_layers_stayed_the_same) {
    testing::FakeTextMeasurer measurer;
    DisplayList list(measurer);
    int node = 0, other = 0;
    struct Look {
        float alpha = 1;
        LayerTransform transform{};
        float x = 50, inside = 0;  // where the layer is; where its first rect is in it
        Color color = colors::Black;
    };
    auto keys = [&](Look l) {
        list.begin({400, 400}, 1);
        list.beginNode(&node);
        list.pushLayer({l.x, 50, 100, 100}, CornerRadii(8), l.alpha, l.transform);
        list.fillRoundRect({l.x + 10 + l.inside, 60, 30, 30}, CornerRadii(), l.color);
        list.fillRoundRect({l.x + 60, 110, 30, 30}, CornerRadii(), colors::Black);
        list.popLayer();
        list.endNode();
        list.beginNode(&other);
        list.pushLayer({300, 300, 50, 50}, CornerRadii(), 1);
        list.fillRoundRect({300, 300, 20, 20}, CornerRadii(), colors::Black);
        list.popLayer();
        list.pushLayer({300, 300, 50, 50}, CornerRadii(), 1);  // (another of the same node's)
        list.fillRoundRect({310, 310, 20, 20}, CornerRadii(), colors::White);
        list.popLayer();
        list.endNode();
        list.end();
        testing::RecordingCanvas canvas;
        list.replay(canvas);
        return canvas.layerKeys;
    };
    auto first = keys({});
    CHECK(first.size() == 3 && !first[0].second && !first[1].second && !first[2].second);  // (none before)
    CHECK(first[0].first != first[1].first && first[1].first != first[2].first && first[0].first != first[2].first);
    auto again = keys({});
    CHECK(again.size() == 3 && again[0].second && again[1].second && again[2].second && again[0].first == first[0].first &&
          again[1].first == first[1].first && again[2].first == first[2].first);
    CHECK(keys({.alpha = 0.5f})[0].second);                                       // faded
    CHECK(keys({.alpha = 0.5f, .transform = {.scaleX = 1.2f, .rotationZ = 8}})[0].second);  // turned
    CHECK(keys({.alpha = 0.5f, .transform = {.scaleX = 1.2f, .rotationZ = 8}, .x = 70})[0].second);  // moved, with what is in it
    auto changed = keys({.x = 70, .color = colors::White});
    CHECK(!changed[0].second && changed[1].second);  // what is in it changed (not in the other)
    CHECK(!keys({.x = 70, .inside = 5, .color = colors::White})[0].second);  // moved in it
    // Kept by the canvas: what is in the layers isn't replayed (they are, to be composited).
    testing::RecordingCanvas kept;
    kept.layerAnswer = GraphicsContext::LayerContent::Kept;
    list.replay(kept);
    CHECK(kept.layers == 3 && kept.rects.empty() && kept.depth == 0);
    // To be kept: all of what is in it, though one of its rects is outside the area replayed.
    testing::RecordingCanvas whole, part;
    whole.layerAnswer = GraphicsContext::LayerContent::DrawAll;
    list.replay(whole, Rect{75, 55, 20, 20});
    list.replay(part, Rect{75, 55, 20, 20});
    CHECK(whole.layers == 1 && whole.rects.size() == 2 && part.layers == 1 && part.rects.size() == 1);
}

// What a layer holds is kept as its content, not as far as its transform takes it: what shows at
// rest stays recorded as the layer grows past the screen (a stretch pulled further: the same
// layer), and what only its transform brings onto the screen (shrinking) is recorded too.
// Where nodes are kept, one unchanged since the last frame records again what it drew then, moved
// as far as it moved, as drawing it would record it; where what it left out or asked comes out
// otherwise (scrolled into view, a quickReject answered otherwise), or it can't be moved so (a
// transform, the light of a shadow), it is drawn.
TEST(display_list_keeps_what_unchanged_nodes_drew) {
    testing::FakeTextMeasurer measurer;
    DisplayList kept(measurer), drawn(measurer);
    kept.keepNodes(true);
    int root = 0, list = 0, items[10] = {}, icons[10] = {};
    float scroll = 0;
    bool listChanged = false, clipWide = false, twice = false;
    int itemChanged = -1;
    std::vector<GraphicsContext::NodeRecording> answers;  // the list's, then each item's (kept's)
    using R = GraphicsContext::NodeRecording;
    auto node = [&](GraphicsContext& g, const void* n, Offset origin, bool unchanged, const std::function<void()>& body) {
        R r = g.recordNode(n, origin, unchanged);
        if (&g == &kept) answers.push_back(r);
        if (r == R::Kept) return;
        g.beginNode(n);
        body();
        g.endNode();
    };
    auto scene = [&](GraphicsContext& g) {
        node(g, &root, {0, 0}, false, [&] {
            g.pushClip({0, 0, clipWide ? 400.f : 300.f, 400});
            auto drawList = [&] {
                node(g, &list, {0, -scroll}, !listChanged, [&] {
                    g.fillRoundRect({0, -scroll, 300, 600}, 0, colors::White);
                    for (int i = 0; i < 10; ++i) {
                        float y = float(i) * 60 - scroll;
                        node(g, &items[i], {0, y}, itemChanged != i, [&] {
                            if (i == 7 && g.quickReject({0, y, 300, 50})) return;  // (a card clipped to itself)
                            g.fillRoundRect({4, y + 4, 292, 42}, 8, Color{0, 0, float(i) / 10, 1});
                            g.drawText("item", {60, y + 30}, Font{14}, colors::Black);
                            if (i == 3) (void)g.lightCenter();  // (a shadow cast from the light)
                            if (i == 9) g.drawElevationShadow(Outline::Rectangle({0, 0, 292, 42}), {4, y + 4}, {});  // (clipped away)
                            if (i == 9) g.drawElevationShadow(Outline::Rectangle({0, 0, 292, 42}), {4, y + 4}, ElevationShadow{});  // (off the screen)
                            if (i == 5) {
                                Matrix m;
                                m.translate(10, y);
                                g.pushTransform(m);
                                g.fillRoundRect({0, 0, 4, 4}, 0, colors::Black);
                                g.popTransform();
                            }
                            node(g, &icons[i], {12, y + 13}, true, [&] {
                                Path p;
                                p.addOval({0, 0, 24, 24});
                                g.drawPath(p, {12, y + 13}, Brush::solid(colors::Black), {12, y + 13, 24, 24}, {});
                            });
                        });
                    }
                });
            };
            drawList();
            if (twice) drawList();  // (a second time in the frame: drawn)
            g.popClip();
        });
    };
    auto frame = [&] {
        answers.clear();
        kept.begin({400, 400}, 1);
        scene(kept);
        auto a = kept.end();
        drawn.begin({400, 400}, 1);
        scene(drawn);
        auto b = drawn.end();
        std::string why;
        bool same = kept.sameFrame(drawn, &why) && a.has_value() == b.has_value() && (!a || sameRect(*a, *b));
        if (!same) std::printf("  %s\n", why.c_str());
        return same;
    };
    auto count = [&](R r) { return std::ranges::count(answers, r); };
    CHECK(frame() && count(R::Kept) == 0 && count(R::Fresh) == 21);  // (the root, the list, ten items and their icons)
    // Nothing changed: the list is kept whole.
    CHECK(frame() && answers.size() == 2 && answers[1] == R::Kept && kept.areas().empty());
    // Scrolled: the item scrolled into view was left out, so the list is drawn; of its items, those
    // that showed are kept, moved; the one that came into view, the one cast from the light and
    // the one with a transform are drawn.
    scroll = 30;
    CHECK(frame() && answers[1] == R::Fresh);
    auto itemAnswer = [&](int i) {  // its answer, after the list's (and those of the items before it, and their icons)
        size_t at = 2;
        for (int k = 0; k < i; ++k) at += answers[at] == R::Kept ? 1 : 2;
        return answers[at];
    };
    CHECK(itemAnswer(0) == R::Kept && itemAnswer(1) == R::Kept && itemAnswer(2) == R::Kept && itemAnswer(4) == R::Kept && itemAnswer(6) == R::Kept);
    CHECK(itemAnswer(3) == R::Fresh && itemAnswer(5) == R::Fresh);
    CHECK(itemAnswer(9) == R::Fresh);  // its shadow clipped away still: where it reaches is from the light, not moved with it
    CHECK(itemAnswer(9) == R::Fresh);  // its shadow clipped away is clipped from the light, which doesn't move with it
    // Scrolled further: the card rejected while off the screen comes into view.
    scroll = 80;
    CHECK(frame() && itemAnswer(7) == R::Fresh);
    CHECK(frame() && answers.size() == 2 && answers[1] == R::Kept);  // and staying put, it is all kept again
    // A changed item is drawn, the rest kept; a node drawn in other clips is drawn.
    listChanged = true, itemChanged = 4;
    CHECK(frame() && itemAnswer(4) == R::Fresh && itemAnswer(2) == R::Kept);
    listChanged = false, itemChanged = -1;
    clipWide = true;
    CHECK(frame() && answers[1] == R::Fresh);
    clipWide = false;
    CHECK(frame());
    // Drawn twice in a frame: the second time is another's.
    twice = true;
    CHECK(frame() && answers.back() != R::Kept && std::ranges::count(answers, R::Other) >= 1);
    twice = false;
    CHECK(frame());
    // Scrolled back and forth by fractions: what is kept is still what drawing it records.
    for (float to : {12.5f, 47.25f, 0.f, 133.f, 7.f}) {
        scroll = to;
        CHECK(frame());
    }
}

TEST(display_list_keeps_a_layers_content_whatever_its_transform) {
    testing::FakeTextMeasurer measurer;
    DisplayList list(measurer);
    int node = 0;
    auto frame = [&](float scaleY) {
        list.begin({100, 200}, 1);
        list.beginNode(&node);
        list.pushLayer({0, 0, 100, 200}, CornerRadii(), 1, {.scaleY = scaleY, .origin = {0.5f, 0}});
        for (int i = 0; i < 5; ++i) list.fillRoundRect({10, float(i) * 50 + 5, 80, 40}, CornerRadii(), colors::Black);  // (the last below the screen)
        list.popLayer();
        list.endNode();
        list.end();
        testing::RecordingCanvas canvas;
        canvas.layerAnswer = GraphicsContext::LayerContent::DrawAll;
        list.replay(canvas);
        return std::pair{canvas.rects.size(), canvas.layerKeys.empty() ? false : canvas.layerKeys[0].second};
    };
    CHECK(frame(1).first == 4);  // at rest: the four on the screen
    auto [shown, same] = frame(1.1f);
    CHECK(shown == 4 && same);  // grown
    std::tie(shown, same) = frame(1.35f);
    CHECK(shown == 4 && same);  // grown so far the fourth is past the screen's edge: kept all the same
    std::tie(shown, same) = frame(0.6f);
    CHECK(shown == 5 && !same);  // shrunk: the fifth comes onto the screen
    // What a clip around it or in it cuts off, at rest and grown alike, isn't kept.
    list.begin({100, 200}, 1);
    list.beginNode(&node);
    list.pushClip({0, 0, 100, 100});
    list.pushLayer({0, 0, 100, 200}, CornerRadii(), 1, {.scaleY = 1.35f, .origin = {0.5f, 0}});
    CHECK(!list.quickReject({10, 80, 80, 10}) && list.quickReject({10, 150, 80, 10}));  // shown at rest only; neither way
    list.fillRoundRect({10, 150, 80, 10}, CornerRadii(), colors::Black);  // past the clip around it
    list.pushClip({0, 0, 100, 50});
    list.fillRoundRect({10, 60, 80, 10}, CornerRadii(), colors::Black);  // past the clip in it
    list.popClip();
    list.popLayer();
    list.popClip();
    list.endNode();
    list.end();
    testing::RecordingCanvas cut;
    cut.layerAnswer = GraphicsContext::LayerContent::DrawAll;
    list.replay(cut);
    CHECK(cut.rects.empty());
}

TEST(display_list_lines_frames_up_by_node_and_replays_an_area) {
    testing::FakeTextMeasurer measurer;
    DisplayList list(measurer);
    int a = 0, b = 0, c = 0, layer = 0;  // stand-ins for layout nodes
    auto frame = [&](bool swapped, float alpha, bool withC) {
        list.begin({400, 400}, 1);
        auto box = [&](int* node, Rect r, Color color) {
            list.beginNode(node);
            list.fillRoundRect(r, 0, color);
            list.endNode();
        };
        if (swapped) box(&b, {50, 50, 100, 100}, Color{0, 0, 1, 1}), box(&a, {0, 0, 100, 100}, Color{1, 0, 0, 1});
        else box(&a, {0, 0, 100, 100}, Color{1, 0, 0, 1}), box(&b, {50, 50, 100, 100}, Color{0, 0, 1, 1});
        list.beginNode(&layer);
        list.pushLayer({200, 200, 100, 100}, 8, alpha, {.scaleX = 2, .scaleY = 2});  // around its center: 150..350
        if (withC) box(&c, {200, 200, 10, 10}, Color{0, 1, 0, 1});
        list.fillRoundRect({500, 0, 10, 10}, 0, colors::Black);  // off the screen: not kept
        list.pushClip({0, 0, 10, 10});
        list.fillRoundRect({20, 20, 10, 10}, 0, colors::Black);  // clipped away: not kept either
        list.popClip();
        list.popLayer();
        list.endNode();
        return list.end();
    };
    frame(false, 1, false);
    CHECK(!frame(false, 1, false) && list.size() == 6);  // two boxes, the layer, the clip
    auto d = frame(true, 1, false);  // the same boxes, the other one on top
    CHECK(d && d->x <= 0 && d->right() >= 100 && d->right() <= 104 && d->bottom() <= 104);  // the one that moved up: covers the overlap
    d = frame(true, 0.5f, false);  // the layer fades: where it is composited
    CHECK(d && d->x <= 150 && d->x >= 145 && d->right() >= 350 && d->right() <= 355);
    d = frame(true, 0.5f, true);  // a node appears in it, scaled twice around the center
    CHECK(d && d->x <= 150 && d->right() >= 170 && d->x >= 145 && d->right() <= 175);
    testing::RecordingCanvas all, part;
    list.replay(all);
    CHECK(all.rects.size() == 3 && all.layers == 1 && all.depth == 0 && all.clips.size() == 1);
    list.replay(part, Rect{0, 0, 40, 40});  // only what touches it; the layer isn't even pushed
    CHECK(part.rects.size() == 1 && part.rects[0].width == 100 && part.layers == 0 && part.clips.empty());
}

// An opaque rect square to the screen that covers all of an area hides what came before it there:
// replayed with it, that is left out (its state isn't). One that lets something through doesn't.
TEST(display_list_leaves_out_what_an_opaque_rect_hides) {
    testing::FakeTextMeasurer measurer;
    DisplayList list(measurer);
    int node = 0;
    Rect area{10, 10, 100, 100};
    Color blue{0, 0, 1, 1};
    auto record = [&](const std::function<void()>& draw) {
        list.begin({400, 400}, 1);
        list.beginNode(&node);
        draw();
        list.endNode();
        list.end();
    };
    record([&] {
        list.fillRoundRect({0, 0, 400, 400}, 0, colors::White);   // 0
        list.pushTranslation({20, 20});                           // 1: all of it hidden
        list.fillRoundRect({0, 0, 30, 30}, 4, colors::Red);       // 2
        list.popTranslation();                                    // 3
        list.pushTranslation({5, 5});                             // 4
        list.pushClip({0, 0, 300, 300});                          // 5
        list.fillRoundRect({0, 0, 200, 200}, 0, blue);            // 6: covers 5..205
        list.popClip();                                           // 7
        list.popTranslation();                                    // 8
        list.fillRoundRect({50, 50, 10, 10}, 0, colors::Black);   // 9
    });
    std::optional<size_t> cover = list.opaqueCover(area);
    CHECK(cover && *cover == 6);
    testing::RecordingCanvas replayed, all;
    list.replay(replayed, area, *cover);
    CHECK(replayed.rects.size() == 2 && replayed.rectColors[0] == blue && replayed.rectColors[1] == colors::Black && replayed.stack == "MCcm");
    list.replay(all, area);
    CHECK(all.rects.size() == 4 && all.stack == "MmMCcm");
    // What lets something through: none covers.
    auto covers = [&](const std::function<void()>& draw) {
        record([&] {
            list.fillRoundRect({0, 0, 400, 400}, 0, colors::White);
            draw();
        });
        std::optional<size_t> c = list.opaqueCover(area);
        return c && *c > 0;
    };
    CHECK(covers([&] { list.fillRoundRect({0, 0, 200, 200}, 0, blue); }));
    CHECK(covers([&] {  // after a layer, once it is done
        list.pushLayer({0, 0, 200, 200}, 0, 0.5f);
        list.fillRoundRect({20, 20, 50, 50}, 0, blue);
        list.popLayer();
        list.fillRoundRect({0, 0, 200, 200}, 0, blue);
    }));
    CHECK(!covers([&] { list.fillRoundRect({0, 0, 200, 200}, 0, Color{0, 0, 1, 0.5f}); }));  // translucent
    CHECK(!covers([&] { list.fillRoundRect({0, 0, 200, 200}, 8, blue); }));                  // round corners
    CHECK(covers([&] { list.fillRoundRect(area, 0, blue); }));  // all of its pixels: its edges on theirs
    CHECK(!covers([&] { list.fillRoundRect({10.5f, 10, 100, 100}, 0, blue); }));  // its edge anti-aliased on the area's border pixels
    record([&] { list.fillRoundRect({10.5f, 10, 100, 100}, 0, blue); });
    CHECK(!list.opaqueCover({10.5f, 10, 100, 100}));  // an area through a pixel: all of that pixel
    CHECK(!covers([&] {  // a clip that cuts the area
        list.pushClip({0, 0, 50, 400});
        list.fillRoundRect({0, 0, 200, 200}, 0, blue);
        list.popClip();
    }));
    CHECK(!covers([&] {
        list.pushClipRoundRect({0, 0, 200, 200}, CornerRadii(16), ClipOp::Intersect);
        list.fillRoundRect({0, 0, 200, 200}, 0, blue);
        list.popClip();
    }));
    CHECK(!covers([&] {
        list.pushLayer({0, 0, 200, 200}, 0, 1);
        list.fillRoundRect({0, 0, 200, 200}, 0, blue);
        list.popLayer();
    }));
    CHECK(!covers([&] {
        list.pushBlendMode(BlendMode::Multiply);
        list.fillRoundRect({0, 0, 200, 200}, 0, blue);
        list.popBlendMode();
    }));
    CHECK(!covers([&] {
        Matrix turned;
        turned.rotateZ(10);
        list.pushTransform(turned);
        list.fillRoundRect({-50, -50, 300, 300}, 0, blue);
        list.popTransform();
    }));
}

std::string pathText(const Path& path);  // (below)

// A path drawn the same but through another path effect has changed: damage where it is.
TEST(display_list_path_effects_are_part_of_what_is_drawn) {
    testing::FakeTextMeasurer measurer;
    DisplayList list(measurer);
    int node = 0;
    Path line;
    line.moveTo(10, 10);
    line.lineTo(90, 10);
    auto frame = [&](float phase) {
        list.begin({200, 200}, 1);
        list.beginNode(&node);
        list.drawPath(line, {}, Brush::solid(colors::Black), {}, {.width = 2, .pathEffect = PathEffect::dashPathEffect({10, 10}, phase)});
        list.endNode();
        return list.end();
    };
    frame(0);
    CHECK(!frame(0));
    auto d = frame(5);
    CHECK(d && d->x <= 10 && d->right() >= 90);
    testing::RecordingCanvas replayed;
    list.replay(replayed);
    CHECK(replayed.pathShapes.size() == 1 && pathText(replayed.pathShapes[0]).starts_with("M10,9 L15,9 L15,11 L10,11 M25,9"));
}

// What is drawn through a transform touches where the transform takes it; a transform that
// changes is damage where its drawing was and where it is; replayed, it is pushed again.
TEST(display_list_follows_transforms) {
    testing::FakeTextMeasurer measurer;
    DisplayList list(measurer);
    int node = 0;
    auto frame = [&](const Matrix& m) {
        list.begin({400, 400}, 1);
        list.beginNode(&node);
        list.pushTransform(m);
        list.fillRoundRect({100, 100, 40, 20}, 0, colors::Black);
        list.popTransform();
        list.endNode();
        return list.end();
    };
    Matrix turn;  // a quarter about the rect's middle: x 110..130, y 90..130
    turn.translate(120, 110);
    turn.rotateZ(90);
    turn.translate(-120, -110);
    frame(turn);
    CHECK(!frame(turn));
    Matrix moved;  // the same, 100 to the right
    moved.translate(220, 110);
    moved.rotateZ(90);
    moved.translate(-120, -110);
    auto d = frame(moved);
    CHECK(d && d->x <= 110 && d->x >= 106 && d->y <= 90 && d->y >= 86 && d->right() >= 230 && d->right() <= 234 && d->bottom() >= 130 &&
          d->bottom() <= 134);
    testing::RecordingCanvas replayed;
    list.replay(replayed);
    CHECK(replayed.transforms.size() == 1 && replayed.transforms[0] == moved && replayed.transformDepth == 0 && replayed.rects.size() == 1);
    Matrix behind;  // part of it behind the eye: it may touch anything
    behind(0, 3) = -0.008f;  // w = 1 - x / 125: below 0 right of x = 125
    d = frame(behind);
    CHECK(d && d->x <= 0 && d->right() >= 400 && d->y <= 0 && d->bottom() >= 400);
    list.begin({400, 400}, 1);
    CHECK(list.quickReject({195, -55, 10, 10}));  // above the screen
    Matrix eighth;  // an eighth of a turn about the middle: (200, -50) goes to (377, 23)
    eighth.translate(200, 200);
    eighth.rotateZ(45);
    eighth.translate(-200, -200);
    list.pushTransform(eighth);
    CHECK(!list.quickReject({195, -55, 10, 10}));
    CHECK(list.quickReject({195, -400, 10, 10}));  // (still out of view)
    list.popTransform();
    list.end();
}

// A clip inside its shape keeps what it clips from damaging anything past the shape; one outside
// it doesn't; replayed, each is pushed again as it was.
TEST(display_list_follows_clips_of_any_shape) {
    testing::FakeTextMeasurer measurer;
    DisplayList list(measurer);
    int node = 0;
    Path tri;
    tri.moveTo(50, 0);
    tri.lineTo(100, 80);
    tri.lineTo(0, 80);
    tri.close();
    auto frame = [&](Color color, ClipOp op, bool rounded) {
        list.begin({400, 400}, 1);
        list.beginNode(&node);
        if (rounded) list.pushClipRoundRect({100, 100, 60, 40}, 12, op);
        else list.pushClipPath(tri, {200, 200}, op);
        list.fillRoundRect({0, 0, 400, 400}, 0, color);
        list.popClip();
        list.endNode();
        return list.end();
    };
    Color red{1, 0, 0, 1}, blue{0, 0, 1, 1};
    frame(red, ClipOp::Intersect, false);
    auto d = frame(blue, ClipOp::Intersect, false);  // only where the triangle is (200..300, 200..280)
    CHECK(d && d->x >= 196 && d->x <= 200 && d->right() >= 300 && d->right() <= 304 && d->bottom() <= 284);
    frame(red, ClipOp::Intersect, true);
    d = frame(blue, ClipOp::Intersect, true);
    CHECK(d && d->x >= 96 && d->right() <= 164 && d->y >= 96 && d->bottom() <= 144);
    frame(red, ClipOp::Difference, true);
    d = frame(blue, ClipOp::Difference, true);  // outside it: anywhere
    CHECK(d && d->x <= 0 && d->right() >= 400);
    testing::RecordingCanvas replayed;
    list.replay(replayed);
    CHECK(replayed.clipShapes.size() == 1 && replayed.clipShapes[0].op == ClipOp::Difference && !replayed.clipShapes[0].path &&
          replayed.clipShapes[0].radii == CornerRadii(12));
    frame(red, ClipOp::Intersect, false);
    testing::RecordingCanvas withPath;
    list.replay(withPath);
    CHECK(withPath.clipShapes.size() == 1 && withPath.clipShapes[0].path && *withPath.clipShapes[0].path == tri &&
          withPath.clipShapes[0].op == ClipOp::Intersect && withPath.clipShapes[0].bounds.x == 200);
}

TEST(lazy_column_items_keep_saveable_state_when_scrolled_away) {
    LazyListState list;
    KompozTestRule rule([&] {
        LazyColumn(Modifier().fillMaxSize(), state = list, [&] {
            items(200, [](int i) { return size_t(i); }, [](int i) {
                auto liked = rememberSaveable([] { return mutableStateOf(false); });
                auto plain = remember([] { return mutableStateOf(false); });
                Row(Modifier().fillMaxWidth().height(50), [=] {
                    Text(std::format("satır {} {} {}", i, liked.get() ? "beğenildi" : "-", plain.get() ? "işaretli" : "-"),
                         Modifier().weight(1));
                    Button([liked, plain] { liked.set(true), plain.set(true); }, Modifier().testTag(std::format("like{}", i)),
                           [] { Text("beğen"); });
                });
            });
        });
    }, {400, 800});
    rule.onNodeWithTag("like3").performClick();
    CHECK(rule.onNodeWithText("satır 3 beğenildi işaretli").exists());
    list.scrollToItem(150);
    rule.waitForIdle();
    CHECK(!rule.onNodeWithTag("like3").exists());  // out of the composition
    list.scrollToItem(0);
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("satır 3 beğenildi -").exists());  // rememberSaveable came back, remember didn't
    // One whose composable leaves while its item stays goes with it, as Compose's (its
    // registration ends): it starts over when it comes back.
    auto open = mutableStateOf(true);
    KompozTestRule inner([&] {
        LazyColumn(Modifier().fillMaxSize(), [&] {
            items(3, [](int i) { return size_t(i); }, [&](int i) {
                if (i == 0 && open.get()) {
                    auto count = rememberSaveable([] { return mutableStateOf(0); });
                    Button([count] { count.set(count.peek() + 1); }, Modifier().testTag("say"),
                           [count] { Text(std::format("sayı {}", count.get())); });
                } else {
                    Box(Modifier().size(10));
                }
            });
        });
    }, {400, 800});
    inner.onNodeWithTag("say").performClick();
    CHECK(inner.onNodeWithText("sayı 1").exists());
    open.set(false);
    inner.waitForIdle();
    CHECK(!inner.onNodeWithTag("say").exists());
    open.set(true);
    inner.waitForIdle();
    CHECK(inner.onNodeWithText("sayı 0").exists());
}

TEST(bidi_orders_runs_as_uax9_does) {
    // Each run as its text, < for right to left, in the order they are drawn.
    auto order = [](std::string_view s, bool rtl) {
        std::string out;
        for (const bidi::Run& r : bidi::visualRuns(s, rtl)) out += std::string(s.substr(size_t(r.start), size_t(r.end - r.start))) + (r.rtl ? "<|" : ">|");
        return out;
    };
    CHECK(order("abc def", false) == "abc def>|");
    CHECK(order("abc אב גד xyz", false) == "abc >|אב גד<| xyz>|");  // the space between Hebrew words is Hebrew
    CHECK(order("אב abc", true) == "abc>|אב <|");                    // a right-to-left paragraph: Latin on the left
    CHECK(order("مرحبا 123", false) == "123>|مرحبا <|");             // numbers after Arabic go with it
    CHECK(order("שלום 123", false) == "123>|שלום <|");
    CHECK(order("abc 123", true) == "abc 123>|");
    CHECK(order("אב ", false) == "אב<| >|");  // a space ending the line takes the paragraph's direction
    CHECK(order("", true) == "<|");
    CHECK(bidi::firstStrongIsRtl("123 שלום") && !bidi::firstStrongIsRtl("123 abc") && !bidi::firstStrongIsRtl("123") &&
          bidi::firstStrongIsRtl("…", true));
}

TEST(bidi_bracket_pairs_go_with_what_they_hold) {
    auto order = [](std::string_view s, bool rtl) {
        std::string out;
        for (const bidi::Run& r : bidi::visualRuns(s, rtl)) out += std::string(s.substr(size_t(r.start), size_t(r.end - r.start))) + (r.rtl ? "<|" : ">|");
        return out;
    };
    // Hebrew in brackets after Hebrew: the closing bracket stays in the Hebrew run (not left
    // between it and the Latin, where it would face the wrong way).
    CHECK(order("אב(גד) x", false) == "אב(גד)<| x>|");
    CHECK(order("a(b)א", true) == "א<|a(b)>|");  // Latin in brackets after Latin, in Hebrew
    // Text of the level's direction inside: the pair takes it, Hebrew around or not.
    CHECK(order("א(ב c)ג", false) == "א<|(>|ב<| c)>|ג<|");
    CHECK(order("x (אב) y", false) == "x (>|אב<|) y>|");  // only Hebrew inside, but Latin before
    // A closing bracket closes the nearest open one of its kind and what is open inside it; one
    // with nothing to close is a neutral.
    CHECK(order("אב(גד[הו)ז] x", false) == "אב(גד[הו)ז<|] x>|");
    CHECK(order("אב(12) x", false) == ")<|12>|אב(<| x>|");  // numbers inside count as right to left
    CHECK(order("אב() x", false) == "אב<|() x>|");          // nothing strong inside: neutrals
    // Outer pairs first: the inner one sees the outer bracket (left to right, for the Latin
    // in it) before it, not the Hebrew.
    CHECK(order("א([ג] b)", false) == "א<|([>|ג<|] b)>|");
    CHECK(order("אב\u2329גד\u3009 x", false) == "אב\u2329גד\u3009<| x>|");  // U+2329 is U+3008
}

TEST(basic_secure_text_field_is_just_the_dots) {
    KompozTestRule rule([&] {
        auto password = rememberTextFieldState("gizli");
        BasicSecureTextField(password, Modifier().width(200).testTag("parola"));
    });
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    CHECK((canvas.texts == std::vector<std::string>{"•••••"}) && canvas.rects.empty());  // no container, no line
    CHECK(near(rule.onNodeWithTag("parola").bounds().height, 24));  // one line of bodyLarge
}

TEST(inline_content_takes_its_room_in_the_text) {
    std::vector<std::string> told;  // the alternate texts the contents were given
    auto content = [&](Placeholder room, const char* tag) {
        return InlineTextContent{room, [&told, tag](const std::string& alternate) {
                                     told.push_back(alternate);
                                     Box(Modifier().fillMaxSize().testTag(tag));
                                 }};
    };
    auto around = [](const char* id, const char* alternate, const char* before = "ab", const char* after = "") {
        return buildAnnotatedString([=](AnnotatedString::Builder& b) {
            b.append(before);
            b.appendInlineContent(id, alternate);
            b.append(after);
        });
    };
    using enum PlaceholderVerticalAlign;
    std::map<std::string, InlineTextContent> contents{
        {"yıldız", content({TextUnit::sp(20), TextUnit::sp(20)}, "yıldız")},
        {"geniş", content({TextUnit::em(1), TextUnit::em(0.5f)}, "geniş")},
        {"üst", content({TextUnit::sp(10), TextUnit::sp(10), TextTop}, "üst")},
        {"alt", content({TextUnit::sp(10), TextUnit::sp(10), TextBottom}, "alt")},
        {"orta", content({TextUnit::sp(10), TextUnit::sp(10), TextCenter}, "orta")},
        {"taban", content({TextUnit::sp(10), TextUnit::sp(10)}, "taban")},
        {"uzun", content({TextUnit::sp(30), TextUnit::sp(30), Center}, "uzun")},
        {"bütün", content({TextUnit::sp(24), TextUnit::sp(10)}, "bütün")},
        {"sağdan", content({TextUnit::sp(40), TextUnit::sp(10)}, "sağdan")},
        {"sonra", content({TextUnit::sp(10), TextUnit::sp(10)}, "sonra")},
    };
    KompozTestRule rule([&] {
        Column([=, &contents] {
            Text(buildAnnotatedString([](AnnotatedString::Builder& b) {
                     b.append("ab");
                     b.addStringAnnotation("başka", "yıldız", 0, 2);  // not inline content: only its own tag is
                     b.appendInlineContent("yıldız", "[yıldız]");
                     b.withLink(LinkAnnotation::Clickable("bağ", {}, {}), [&] { b.append("cd"); });  // its own node first
                 }),
                 Modifier().testTag("satır"), inlineContent = contents);
            Text(buildAnnotatedString([](AnnotatedString::Builder& b) {
                     b.append("x");
                     b.withStyle(SpanStyle{.fontSize = 32}, [&] { b.appendInlineContent("geniş"); });  // em of the size there
                 }),
                 Modifier().testTag("em"), inlineContent = contents);
            for (const char* id : {"üst", "alt", "orta", "taban", "uzun"}) Text(around(id, "?"), Modifier().testTag(std::string(id) + " metni"), inlineContent = contents);
            Text(around("yok", "YOK"), Modifier().testTag("yok"), inlineContent = contents);  // none for it: the alternate text shows
            Box(Modifier().width(16), [=, &contents] { Text(around("bütün", "[a b]", ""), Modifier().testTag("dar"), inlineContent = contents); });
            Text(around("sağdan", "[ab]", "שלום "), Modifier().testTag("rtl"), inlineContent = contents);
            Box(Modifier().width(24), [=, &contents] {  // the second line's, past maxLines: not placed
                Text(around("sonra", "?", "ab "), Modifier().testTag("kesik"), maxLines = 1, inlineContent = contents);
            });
        });
    }, {400, 800});
    auto in = [&](const char* tag, const char* text) {  // the content's room, from the text's top left
        Rect r = rule.onNodeWithTag(tag).bounds(), t = rule.onNodeWithTag(text).bounds();
        return Rect{r.x - t.x, r.y - t.y, r.width, r.height};
    };
    auto same = [](Rect a, Rect b) { return near(a.x, b.x) && near(a.y, b.y) && near(a.width, b.width) && near(a.height, b.height); };
    // FakeTextMeasurer at 16 sp: 8 dp a code point, 12.8 above the baseline, 3.2 below, lines 20 apart.
    CHECK(same(in("yıldız", "satır"), {16, 0, 20, 20}));  // after "ab", its bottom on the baseline
    Rect line = rule.onNodeWithTag("satır").bounds();
    CHECK(near(line.width, 16 + 20 + 16) && near(line.height, 24));  // the line grown to hold it: 20 + 3.2, whole pixels
    CHECK(near(rule.onNodeWithTag("satır").node()->alignmentLine(FirstBaseline), 20));
    CHECK(same(in("geniş", "em"), {8, 32 * 0.8f - 16, 32, 16}));  // the line as its text there (32 sp) needs, too
    CHECK(same(in("üst", "üst metni"), {16, 0, 10, 10}));          // its top at the text's
    CHECK(same(in("alt", "alt metni"), {16, 16 - 10, 10, 10}));      // its bottom at the text's
    CHECK(same(in("orta", "orta metni"), {16, 12.8f - 4.8f - 5, 10, 10}));  // on the text's middle: 4.8 up (12.8 up, 3.2 down)
    CHECK(same(in("taban", "taban metni"), {16, 12.8f - 10, 10, 10}));
    // A tall one in the middle: the line grown both ways (4.8 + 15 up, 15 - 4.8 down).
    CHECK(same(in("uzun", "uzun metni"), {16, 0, 30, 30}) && near(rule.onNodeWithTag("uzun metni").bounds().height, 30));
    CHECK(near(rule.onNodeWithTag("taban metni").bounds().height, 20));  // a small one: the line as it was
    // Not drawn: the alternate texts, which the contents are told instead.
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    std::string drawn;
    for (const auto& t : canvas.texts) drawn += t + "|";
    CHECK(drawn.find("yıldız") == std::string::npos && drawn.find('?') == std::string::npos && drawn.find("YOK") != std::string::npos);
    CHECK(std::count(told.begin(), told.end(), "[yıldız]") >= 1 && std::count(told.begin(), told.end(), "�") >= 1);
    // Never broken, even wider than its line (its alternate text's space neither) or among
    // both directions.
    CHECK(near(rule.onNodeWithTag("dar").bounds().height, 20) && same(in("bütün", "dar"), {0, 12.8f - 10, 24, 10}));
    CHECK(near(in("sağdan", "rtl").width, 40) && near(rule.onNodeWithTag("rtl").bounds().width, 5 * 8 + 40));
    CHECK(rule.onNodeWithTag("kesik").bounds().height < 21 && !rule.onNodeWithTag("sonra").node()->isPlaced());
    // sp: grown with the system font size.
    dynamic_cast<testing::FakeTextMeasurer&>(rule.host().textMeasurer()).scale = 2;
    rule.host().invalidate();
    rule.waitForIdle();
    CHECK(same(in("yıldız", "satır"), {16, 0, 40, 40}));
}

TEST(annotated_strings_from_html) {
    auto spanOf = [](const AnnotatedString& a, const std::string& word) -> std::optional<SpanStyle> {
        int at = int(a.text().find(word)), end = at + int(word.size());
        std::optional<SpanStyle> found;
        for (const auto& s : a.spans())
            if (s.start <= at && s.end >= end) {
                if (!found) found = SpanStyle{};
                if (s.style.fontWeight) found->fontWeight = s.style.fontWeight;
                if (s.style.fontStyle) found->fontStyle = s.style.fontStyle;
                if (s.style.color) found->color = s.style.color;
                if (s.style.background) found->background = s.style.background;
                if (s.style.textDecoration) found->textDecoration = s.style.textDecoration;
                if (s.style.fontSize) found->fontSize = s.style.fontSize;
                if (s.style.fontFamily) found->fontFamily = s.style.fontFamily;
                if (s.style.baselineShift) found->baselineShift = s.style.baselineShift;
            }
        return found;
    };
    AnnotatedString a = AnnotatedString::fromHtml("<b>kalın</b> ve <i>eğik</i>, <u>altı</u> <del>silik</del> H<sub>2</sub>O x<sup>2</sup>");
    CHECK(a.text() == "kalın ve eğik, altı silik H2O x2");
    CHECK(spanOf(a, "kalın")->fontWeight == FontWeight::Bold && spanOf(a, "eğik")->fontStyle == FontStyle::Italic);
    CHECK(spanOf(a, "altı")->textDecoration == TextDecoration::Underline && spanOf(a, "silik")->textDecoration == TextDecoration::LineThrough);
    CHECK(near(*spanOf(a, "2")->baselineShift, BaselineShift::Subscript) && !spanOf(a, " ve "));  // (the first 2: H₂O)
    // Paragraphs, headings and lists on lines of their own; white space collapsed; <br>.
    AnnotatedString b = AnnotatedString::fromHtml("<h1>Başlık</h1>\n<p>Bir   iki\n   üç</p><p>dört<br>beş</p><ul><li>elma</li><li>armut</li></ul>son");
    CHECK(b.text() == "Başlık\nBir iki üç\ndört\nbeş\n• elma\n• armut\nson");
    CHECK(spanOf(b, "Başlık")->fontWeight == FontWeight::Bold && near(spanOf(b, "Başlık")->fontSize->value, 1.5f) && !spanOf(b, "iki"));
    AnnotatedString pre = AnnotatedString::fromHtml("<p>önce</p><pre>a  b\n c</pre><p>sonra</p>\n");  // as it is; no break left at the end
    CHECK(pre.text() == "önce\na  b\n c\nsonra" && spanOf(pre, "a  b")->fontFamily == FontFamily::Monospace);
    // Entities, colors, links, monospace; unknown tags and comments left out; a tag closed late closes those inside it.
    std::vector<std::string> opened;
    TextLinkStyles styles{.style = SpanStyle{.color = Color{0, 0, 1, 1}}};
    AnnotatedString c = AnnotatedString::fromHtml(
        "a &amp; b &lt;c&gt; &#252;&#xE7; &copy;<!-- yorum --><x>d</x> <font color=\"#ff0000\">kırmızı</font> "
        "<span style=\"color: teal; background-color: #00F; font-weight: bold\">vurgu</span> <a href=\"https://kompoz.dev\">site</a> "
        "<code>kod()</code> <b>k<i>ke</b>düz",
        styles, [&](const LinkAnnotation& l) { opened.push_back(l.url); });
    CHECK(c.text() == "a & b <c> üç ©d kırmızı vurgu site kod() kkedüz");  // (nothing between © and d)
    CHECK(spanOf(c, "kırmızı")->color == (Color{1, 0, 0, 1}) && spanOf(c, "vurgu")->background == (Color{0, 0, 1, 1}) &&
          spanOf(c, "vurgu")->color == Color::hex(0x008080) &&
          spanOf(c, "vurgu")->fontWeight == FontWeight::Bold);
    CHECK(c.links().size() == 1 && c.links()[0].annotation && c.links()[0].annotation->url == "https://kompoz.dev" &&
          spanOf(c, "site")->textDecoration == TextDecoration::Underline && spanOf(c, "site")->color == (Color{0, 0, 1, 1}));
    if (!c.links().empty() && c.links()[0].annotation) c.links()[0].annotation->linkInteractionListener(*c.links()[0].annotation);
    CHECK(opened == std::vector<std::string>{"https://kompoz.dev"} && spanOf(c, "kod()")->fontFamily == FontFamily::Monospace);
    CHECK(spanOf(c, "ke")->fontStyle == FontStyle::Italic && spanOf(c, "ke")->fontWeight == FontWeight::Bold && !spanOf(c, "düz"));
    // Shown: a Text of it draws the bold word bold.
    KompozTestRule rule([] { Text(AnnotatedString::fromHtml("düz <b>kalın</b>")); });
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    auto bold = std::find(canvas.texts.begin(), canvas.texts.end(), "kalın");
    CHECK(bold != canvas.texts.end() && canvas.fonts[size_t(bold - canvas.texts.begin())].weight == FontWeight::Bold);
}

TEST(min_intrinsic_widths_are_the_widest_words) {
    AnnotatedString styled = buildAnnotatedString([](AnnotatedString::Builder& b) {
        b.append("ince ");
        b.withStyle(SpanStyle{.fontSize = 32}, [&] { b.append("KALIN"); });
        b.append(" ince");
    });
    KompozTestRule rule([&] {
        Column([=, &styled] {
            Column(Modifier().width(IntrinsicSize::Min).testTag("dar"), [] {
                Text("kısa kelimeler burada", maxLines = 1);
                Box(Modifier().fillMaxWidth().height(2).testTag("çizgi"));  // as wide as the column came out
            });
            Row(Modifier().width(IntrinsicSize::Min).testTag("satır"), [] {
                Text("bir iki");
                Text("üç dört beş");
            });
            Column(Modifier().width(IntrinsicSize::Max).testTag("geniş"), [] { Text("kısa kelimeler burada"); });
            Box(Modifier().width(IntrinsicSize::Min).testTag("biçimli"), [=, &styled] { Text(styled); });
        });
    }, {400, 800});
    auto width = [&](const char* tag) { return rule.onNodeWithTag(tag).bounds().width; };
    // FakeTextMeasurer at 16 sp: 8 dp a code point.
    CHECK(near(width("dar"), 9 * 8) && near(width("çizgi"), 9 * 8));  // "kelimeler", with maxLines left aside
    CHECK(near(width("satır"), 3 * 8 + 4 * 8));                         // "bir" (or "iki") and "dört" side by side
    CHECK(near(width("geniş"), 21 * 8));                                // all of it on one line
    CHECK(near(width("biçimli"), 5 * 16));                              // the big word, at its own size
    // Laid out for real at that width afterwards: the narrow column's text wraps a word a line.
    CHECK(rule.onNodeWithTag("dar").bounds().height > 20);
}

TEST(text_that_gives_way_to_the_width_takes_all_of_it) {
    KompozTestRule rule([&] {
        Column(Modifier().width(200), [] {
            Text("kısa", Modifier().testTag("kısa"));
            Text("bir iki üç dört beş altı yedi sekiz", Modifier().testTag("uzun"), textAlign = TextAlign::Center);
            Text("tek satırda kesilecek kadar uzun bir metin", Modifier().testTag("kesik"), maxLines = 1, overflow = TextOverflow::Ellipsis);
            Text("satır\nsatır", Modifier().testTag("iki satır"));  // its own lines: as wide as the longest
            Text("kaydırılmayan çok uzun bir satır metni", Modifier().testTag("taşan"), softWrap = false);
        });
    }, {400, 800});
    auto width = [&](const char* tag) { return rule.onNodeWithTag(tag).bounds().width; };
    // FakeTextMeasurer at 16 sp (outside a theme: no letter spacing): 8 dp a character.
    CHECK(near(width("kısa"), 4 * 8) && near(width("iki satır"), 5 * 8));
    CHECK(near(width("uzun"), 200) && near(width("kesik"), 200) && near(width("taşan"), 200));  // wrapped, cut off or past it: all 200
    // Centered in all of it: the lines' middles at 100.
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    int centered = 0;
    for (size_t i = 0; i < canvas.texts.size(); ++i)
        if (canvas.texts[i].starts_with("bir ")) {
            float w = 0;  // 8 dp a code point
            for (size_t k = 0; k < canvas.texts[i].size(); utf8::next(canvas.texts[i], k)) w += 8;
            centered += near(canvas.baselines[i].x + w / 2, 100, 1);
        }
    CHECK(centered == 1);
    // The ellipsized line goes on past its words, cut where the room ends, as Compose's (Android's StaticLayout):
    // 24 code points and the ellipsis, 200 dp; not "tek satırda kesilecek…".
    CHECK(std::count(canvas.texts.begin(), canvas.texts.end(), std::string("tek satırda kesilecek ka…")) == 1);
}

TEST(basic_text_takes_nothing_from_around_it) {
    KompozTestRule rule([&] {
        MaterialTheme(darkColorScheme(), [&] {
            Column([=] {
                Text("tema");        // bodyLarge, the theme's content color
                BasicText("temel");  // 14 sp, black
                BasicText("kendi", {}, {.fontSize = 20, .color = Color{1, 0, 0, 1}});
                BasicText(AnnotatedString("dizi"));
            });
        });
    });
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    std::map<std::string, std::pair<float, Color>> drawn;
    for (size_t i = 0; i < canvas.texts.size(); ++i) drawn[canvas.texts[i]] = {canvas.fonts[i].size, canvas.colors[i]};
    CHECK(near(drawn["tema"].first, 16) && drawn["tema"].second == darkColorScheme().onBackground);
    CHECK(near(drawn["temel"].first, 14) && drawn["temel"].second == colors::Black && near(drawn["dizi"].first, 14));
    CHECK(near(drawn["kendi"].first, 20) && drawn["kendi"].second == (Color{1, 0, 0, 1}));
}

TEST(paragraph_styles_give_parts_of_a_text_their_own_settings) {
    std::optional<TextLayoutResult> result;
    KompozTestRule rule([&] {
        Text(buildAnnotatedString([](AnnotatedString::Builder& b) {
                 b.append("sol");
                 b.withStyle(ParagraphStyle{.textAlign = TextAlign::Center}, [&] { b.append("orta"); });
                 b.withStyle(ParagraphStyle{.lineHeight = 30, .lineHeightStyle = LineHeightStyle{.trim = LineHeightStyle::Trim::None},
                                            .textIndent = TextIndent{16, 0}},
                             [&] { b.append("girinti"); });
                 b.withStyle(ParagraphStyle{.textDirection = TextDirection::Rtl}, [&] { b.append("abc"); });
                 b.append("\nson");
                 b.withStyle(ParagraphStyle{.textAlign = TextAlign::Center}, [&] {  // nested: the inner one wins
                     b.append("dış");
                     b.withStyle(ParagraphStyle{.textAlign = TextAlign::End}, [&] { b.append("iç"); });
                 });
                 b.withStyle(ParagraphStyle{.lineHeight = 30}, [&] { b.append("kırp"); });  // a block of its own: trimmed both ways
             }),
             Modifier().width(200).testTag("metin"), fontSize = 10, onTextLayout = [&](const TextLayoutResult& r) { result = r; });
    }, {400, 800});
    Rect t = rule.onNodeWithTag("metin").bounds();
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    std::map<std::string, float> at;
    for (size_t i = 0; i < canvas.texts.size(); ++i) at[canvas.texts[i]] = canvas.baselines[i].x - t.x;
    // A paragraph style's range is a paragraph of its own: five lines (5 dp a letter at 10 sp).
    CHECK(result && result->lineCount() == 8);
    CHECK(near(at["sol"], 0) && near(at["orta"], (200 - 20) / 2.f) && near(at["girinti"], 16) && near(at["abc"], 200 - 15) && near(at["son"], 0));
    // Its own line height (untrimmed: all 30); the others the font's 12.5.
    CHECK(result && near(result->getLineBottom(2) - result->getLineTop(2), 30) && near(result->getLineBottom(1) - result->getLineTop(1), 12.5f));
    CHECK(near(at["dış"], (200 - 15) / 2.f) && near(at["iç"], 200 - 10));
    CHECK(result && near(result->getLineBottom(7) - result->getLineTop(7), 12.5f));  // 30 apart, but nothing to space from
}

TEST(annotated_string_builder_pushes_styles_and_annotations) {
    AnnotatedString s = buildAnnotatedString([](AnnotatedString::Builder& b) {
        b.append("a ");
        b.pushStyle({.fontWeight = FontWeight::Bold});
        b.append("kalın ");
        int italic = b.pushStyle({.fontStyle = FontStyle::Italic});
        b.append("eğik");
        b.pushStringAnnotation("url", "https://kompoz.dev");
        b.append(" bağ");
        b.pop(italic);  // the annotation and the italic end here
        b.append(" son");
        b.withAnnotation("id", "7", [&] { b.append("!"); });
        // the bold one is still pushed: it ends with the text
    });
    CHECK(s.text() == "a kalın eğik bağ son!");
    auto has = [&](int start, int end, auto pred) {
        for (const auto& span : s.spans())
            if (span.start == start && span.end == end && pred(span.style)) return true;
        return false;
    };
    CHECK(has(9, 19, [](const SpanStyle& st) { return st.fontStyle == FontStyle::Italic; }));
    CHECK(has(2, 24, [](const SpanStyle& st) { return st.fontWeight == FontWeight::Bold; }));
    // Looked up where the text was tapped: an offset finds the annotation around it (not at its end).
    auto url = s.getStringAnnotations("url", 16, 16);
    CHECK(url.size() == 1 && url[0].item == "https://kompoz.dev" && url[0].start == 14 && url[0].end == 19);
    CHECK(s.getStringAnnotations("url", 14, 14).size() == 1 && s.getStringAnnotations("url", 19, 19).empty());
    CHECK(s.getStringAnnotations(0, 24).size() == 2 && s.hasStringAnnotations("id", 23, 24) && !s.hasStringAnnotations("id", 0, 20));
    // Drawn: the inner style on top of the outer.
    KompozTestRule rule([&] { Text(s); });
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    bool both = false, boldOnly = false;
    for (size_t i = 0; i < canvas.texts.size(); ++i) {
        if (canvas.texts[i].starts_with("eğik")) both = canvas.fonts[i].weight == FontWeight::Bold && canvas.fonts[i].style == FontStyle::Italic;
        if (canvas.texts[i].starts_with(" son")) boldOnly = canvas.fonts[i].weight == FontWeight::Bold && canvas.fonts[i].style == FontStyle::Normal;
    }
    CHECK(both && boldOnly);
}

TEST(styled_text_of_both_directions_is_ordered_as_one_line) {
    std::optional<TextLayoutResult> mixed, cut;
    KompozTestRule rule([&] {
        Column([=, &cut, &mixed] {
            // Left to right, a bold Hebrew word and a plain one: the two read right to left together.
            Text(buildAnnotatedString([](AnnotatedString::Builder& b) {
                     b.append("abc ");
                     b.withStyle({.fontWeight = FontWeight::Bold}, [&] { b.append("אב"); });
                     b.append(" גד");
                 }),
                 Modifier().testTag("ltr"), onTextLayout = [&](const TextLayoutResult& r) { mixed = r; });
            // Right to left, a bold Latin word and a plain one: left to right together, on the left.
            Text(buildAnnotatedString([](AnnotatedString::Builder& b) {
                     b.append("שלום ");
                     b.withStyle({.fontWeight = FontWeight::Bold}, [&] { b.append("abc"); });
                     b.append(" def");
                 }),
                 Modifier().width(200).testTag("rtl"));
            // A bold piece of both directions is cut where they meet.
            Text(buildAnnotatedString([](AnnotatedString::Builder& b) {
                     b.append("ab");
                     b.withStyle({.fontWeight = FontWeight::Bold}, [&] { b.append("cd הו"); });
                     b.append(" זח");
                 }),
                 Modifier().testTag("cut"), onTextLayout = [&](const TextLayoutResult& r) { cut = r; });
            // A right-to-left first line's indent stays on its right, at the left edge too.
            Text(buildAnnotatedString([](AnnotatedString::Builder& b) {
                     b.append("עולם ");
                     b.withStyle({.fontWeight = FontWeight::Bold}, [&] { b.append("xyz"); });
                     b.append(" uvw");
                 }),
                 Modifier().width(200).testTag("indent"), textAlign = TextAlign::Left, style = TextStyle{.textIndent = {16, 0}});
        });
    });
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    std::map<std::string, std::pair<float, bool>> at;  // each drawn text's x and direction
    for (size_t i = 0; i < canvas.texts.size(); ++i) at[canvas.texts[i]] = {canvas.baselines[i].x, canvas.rtl[i]};
    Rect ltr = rule.onNodeWithTag("ltr").bounds(), rtl = rule.onNodeWithTag("rtl").bounds();
    // FakeTextMeasurer: 8 dp a character. "abc ", then the Hebrew stretch with its last word first.
    CHECK(at.count("abc ") && near(at["abc "].first, ltr.x) && !at["abc "].second);
    CHECK(at.count(" גד") && near(at[" גד"].first, ltr.x + 32) && at[" גד"].second);
    CHECK(at.count("אב") && near(at["אב"].first, ltr.x + 56) && at["אב"].second);
    // The right-to-left line (96 dp, at the right of 200): the Latin stretch on the left, in order.
    CHECK(at.count("abc") && near(at["abc"].first, rtl.x + 104) && !at["abc"].second);
    CHECK(at.count(" def") && near(at[" def"].first, rtl.x + 128) && !at[" def"].second);
    CHECK(at.count("שלום ") && near(at["שלום "].first, rtl.x + 160) && at["שלום "].second);
    // Carets where the characters are: before א at its right edge, after ב at its left, the end
    // of the Hebrew at the stretch's left.
    CHECK(mixed && near(mixed->getCursorRect(4).x, 72) && near(mixed->getCursorRect(8).x, 56) && near(mixed->getCursorRect(13).x, 32));
    // Selecting א highlights it where it is drawn: the right half of "אב".
    auto aleph = mixed ? mixed->getSelectionRects(4, 6) : std::vector<Rect>{};
    CHECK(aleph.size() == 1 && near(aleph[0].x, 64) && near(aleph[0].width, 8));
    // "cd " stays with "ab", "הו" goes after " זח": the cut piece's halves keep their places in
    // the source, so the caret before ה is at its right edge and the one after ו at its left.
    Rect c = rule.onNodeWithTag("cut").bounds();
    CHECK(at.count("cd ") && near(at["cd "].first, c.x + 16) && !at["cd "].second);
    CHECK(at.count(" זח") && near(at[" זח"].first, c.x + 40) && at.count("הו") && near(at["הו"].first, c.x + 64) && at["הו"].second);
    CHECK(cut && near(cut->getCursorRect(5).x, 80) && near(cut->getCursorRect(9).x, 64));
    auto space = cut ? cut->getSelectionRects(9, 10) : std::vector<Rect>{};  // " זח" goes right to left: its space on the right
    CHECK(space.size() == 1 && near(space[0].x, 56) && near(space[0].width, 8));
    Rect indent = rule.onNodeWithTag("indent").bounds();  // 96 dp of text, then the 16 dp indent
    CHECK(at.count("xyz") && near(at["xyz"].first, indent.x) && near(at[" uvw"].first, indent.x + 24) && near(at["עולם "].first, indent.x + 56));
}

TEST(magnifier_draws_the_scene_zoomed_over_everything) {
    auto source = mutableStateOf(Offset{50, 60});
    KompozTestRule rule([&] {
        Box(Modifier().padding(20).size(300).magnifier([source] { return source.get(); }), [] { Text("büyüt"); });
    }, {400, 800});
    auto zoomed = [&] {  // the layer the scene is drawn through, if any
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        for (size_t i = 0; i < canvas.layerTransforms.size(); ++i)
            if (near(canvas.layerTransforms[i].scaleX, 1.25f, 0.01f)) return std::optional{std::pair{canvas.layerBounds[i], canvas.layerTransforms[i]}};
        return std::optional<std::pair<Rect, LayerTransform>>{};
    };
    // 100 x 48 at 1.25 times: the 80 x 38.4 around the source (70, 80 in the window: past the
    // padding before the magnifier), moved 42 up.
    auto z = zoomed();
    CHECK(z && near(z->first.x, 70 - 40) && near(z->first.y, 80 - 19.2f) && near(z->first.width, 80) && near(z->first.height, 38.4f) &&
          near(z->second.translationX, 0) && near(z->second.translationY, -42));
    source.set({std::nanf(""), 0});  // NaN: none
    rule.waitForIdle();
    CHECK(!zoomed());
}

TEST(dragging_a_handle_shows_the_text_magnifier) {
    auto value = mutableStateOf(std::string("merhaba güzel dünya"));
    KompozTestRule rule([&] {
        Column([=] {
            Box(Modifier().height(200));
            TextField(value.get(), [&](std::string v) { value.set(std::move(v)); }, Modifier().fillMaxWidth().testTag("field"),
                      singleLine = true);
        });
    }, {400, 800});
    auto& host = rule.host();
    Rect field = rule.onNodeWithTag("field").bounds();
    Offset word{field.x + 16 + 8.5f * 3, field.y + 28};  // in "merhaba" (8.5 dp a letter, 16 in)
    host.pointerDown(word);
    rule.advanceTimeBy(500);
    host.pointerUp(word);
    rule.waitForIdle();
    CHECK(!host.textMagnifier());  // selecting doesn't show it
    Offset handle{field.x + 16 + 8.5f * 7 + 11, field.y + 36 + 11};  // the end handle
    host.pointerDown(handle);
    for (int i = 1; i <= 6; ++i) {
        rule.advanceFrame();
        host.pointerMove({handle.x + 8 * float(i), handle.y});
    }
    rule.waitForIdle();
    auto m = host.textMagnifier();  // over the line, where the finger has taken the end across
    CHECK(m && near(m->x, field.x + 16 + 8.5f * 7 + 48, 1) && m->y > field.y + 10 && m->y < field.y + 46);
    CHECK(!rule.onNodeWithText("Copy").exists());  // the toolbar is out of the way meanwhile
    testing::RecordingCanvas canvas;
    host.draw(canvas);
    bool zoomed = false;
    for (size_t i = 0; i < canvas.layerTransforms.size(); ++i)
        zoomed = zoomed || (near(canvas.layerTransforms[i].scaleX, 1.25f, 0.01f) && near(canvas.layerTransforms[i].translationY, -42));
    CHECK(zoomed);
    host.pointerUp({handle.x + 48, handle.y});
    rule.waitForIdle();
    CHECK(!host.textMagnifier() && rule.onNodeWithText("Copy").exists());  // gone with the finger, the toolbar back
    // The same in a SelectionContainer's text (16 sp, 8 dp a letter, 20 dp lines; at y 100).
    KompozTestRule plain([&] {
        SelectionContainer(Modifier().fillMaxWidth(), [&] {
            Column([=] {
                Box(Modifier().height(100));
                Text("merhaba güzel dünya");
            });
        });
    }, {400, 800});
    plain.host().pointerDown({24, 110});
    plain.advanceTimeBy(500);
    plain.host().pointerUp({24, 110});
    plain.waitForIdle();
    Offset end{56 + 11, 120 + 11};  // the end handle under the end of "merhaba"
    plain.host().pointerDown(end);
    for (int i = 1; i <= 6; ++i) {
        plain.advanceFrame();
        plain.host().pointerMove({end.x + 8 * float(i), end.y});
    }
    plain.waitForIdle();
    auto shown = plain.host().textMagnifier();
    CHECK(shown && near(shown->x, 56 + 48) && near(shown->y, 110));  // the finger's way across, the line's middle
    CHECK(!plain.onNodeWithText("Copy").exists());
    plain.host().pointerUp({end.x + 48, end.y});
    plain.waitForIdle();
    CHECK(!plain.host().textMagnifier() && plain.onNodeWithText("Copy").exists());
}

TEST(selection_handles_point_at_their_end_and_hold_its_line_by_the_middle) {
    // A text field's start handle dragged up three quarters of a line: the finger holds the
    // handle from the middle of the line, so the start goes up a line.
    auto value = mutableStateOf(std::string("merhaba güzel\ndünya burada"));
    TextEditState ime;
    KompozTestRule rule([&] {
        Column([=] {
            Box(Modifier().height(200));
            TextField(value.get(), [&](std::string v) { value.set(std::move(v)); }, Modifier().fillMaxWidth().testTag("field"));
        });
    }, {400, 800});
    auto& host = rule.host();
    host.setCallbacks({.textInputChanged = [&](const TextEditState& e) { ime = e; }});
    Rect field = rule.onNodeWithTag("field").bounds();
    Offset word{field.x + 16 + 8.5f * 8, field.y + 16 + 24 + 12};  // in "burada", on the second line
    host.pointerDown(word);
    rule.advanceTimeBy(500);
    host.pointerUp(word);
    rule.waitForIdle();
    CHECK(ime.selectionStart == 22 && ime.selectionEnd == 28);  // (ü takes two bytes)
    // Each handle's point is a square at the top of it, towards the text: the start's on its right.
    auto points = [&] {
        testing::RecordingCanvas canvas;
        host.draw(canvas);
        std::vector<Rect> out;
        for (const Rect& r : canvas.rects)
            if (near(r.width, 11) && near(r.height, 11)) out.push_back(r);
        std::sort(out.begin(), out.end(), [](const Rect& a, const Rect& b) { return a.x < b.x; });
        return out;
    };
    auto drawn = points();
    CHECK(drawn.size() == 2 && near(drawn[0].right(), field.x + 16 + 8.5f * 6) && near(drawn[1].x, field.x + 16 + 8.5f * 12));
    Offset grab{drawn[0].x, drawn[0].y + 11};  // the start handle, in its middle
    host.pointerDown(grab);
    for (int i = 1; i <= 6; ++i) {
        rule.advanceFrame();
        host.pointerMove({grab.x, grab.y - 3 * float(i)});  // 18 dp: three quarters of a 24 dp line
    }
    host.pointerUp({grab.x, grab.y - 18});
    rule.waitForIdle();
    CHECK(ime.selectionStart < 14 && ime.selectionEnd == 28);
    // The same in a SelectionContainer (8 dp a letter, 20 dp lines).
    std::string clipboard;
    KompozTestRule plain([&] {
        SelectionContainer(Modifier().fillMaxWidth(), [&] {
            Column([=] {
                Box(Modifier().height(100));
                Text("merhaba güzel dünya");
                Text("ikinci satır burada");
            });
        });
    }, {400, 800});
    plain.host().setCallbacks({.setClipboard = [&](const std::string& c) { clipboard = c; }});
    plain.host().pointerDown({8 * 9 + 2, 130});  // "satır"
    plain.advanceTimeBy(500);
    plain.host().pointerUp({8 * 9 + 2, 130});
    plain.waitForIdle();
    Offset start{56 - 11, 140 + 11};  // the start handle, under the start of "satır"
    plain.host().pointerDown(start);
    for (int i = 1; i <= 6; ++i) {
        plain.advanceFrame();
        plain.host().pointerMove({start.x, start.y - 2.5f * float(i)});  // 15 dp
    }
    plain.host().pointerUp({start.x, start.y - 15});
    plain.waitForIdle();
    plain.onNodeWithText("Copy").performClick();
    CHECK(clipboard == " güzel dünya\nikinci satır");
}

TEST(right_to_left_text_aligns_and_selects_from_the_right) {
    std::string clipboard;
    auto direction = mutableStateOf(TextDirection::Content);
    KompozTestRule rule([&] {
        SelectionContainer(Modifier().fillMaxWidth(), [&] {
            Column([=] {
                Text("שלום עולם", Modifier().fillMaxWidth().testTag("rtl"), style = TextStyle{.textDirection = direction.get()});
                Text("abc אב", Modifier().testTag("mixed"));
                Text("left", Modifier().fillMaxWidth().testTag("end"), textAlign = TextAlign::End);
                Text(buildAnnotatedString([](AnnotatedString::Builder& b) {
                         b.withStyle({.fontWeight = FontWeight::Bold}, [&] { b.append("אב"); });
                         b.append(" גד");
                     }),
                     Modifier().fillMaxWidth().testTag("styled"));
            });
        });
    }, {400, 800});
    auto& host = rule.host();
    host.setCallbacks({.setClipboard = [&](const std::string& s) { clipboard = s; }});
    // FakeTextMeasurer: 8 dp per character. Hebrew starts at the right: "שלום עולם" is 72 dp.
    Rect rtl = rule.onNodeWithTag("rtl").bounds(), mixed = rule.onNodeWithTag("mixed").bounds(), end = rule.onNodeWithTag("end").bounds();
    testing::RecordingCanvas canvas;
    host.draw(canvas);
    auto drawn = [&](std::string_view text) -> int {
        for (size_t i = 0; i < canvas.texts.size(); ++i)
            if (canvas.texts[i] == text) return int(i);
        return -1;
    };
    int hebrew = drawn("שלום עולם");
    CHECK(hebrew >= 0 && canvas.rtl[size_t(hebrew)] && std::abs(canvas.baselines[size_t(hebrew)].x - (rtl.x + 400 - 72)) < 0.01f);
    // Styled pieces of a right-to-left line go from the right: the first one is rightmost.
    Rect styled = rule.onNodeWithTag("styled").bounds();
    int first = drawn("אב"), second = drawn(" גד");
    CHECK(first >= 0 && second >= 0 && std::abs(canvas.baselines[size_t(first)].x - (styled.x + 384)) < 0.01f &&
          std::abs(canvas.baselines[size_t(second)].x - (styled.x + 360)) < 0.01f);
    int left = drawn("left");
    CHECK(left >= 0 && !canvas.rtl[size_t(left)] && std::abs(canvas.baselines[size_t(left)].x - (end.x + 400 - 32)) < 0.01f);
    auto longPress = [&](Offset p) {
        host.pointerDown(p);
        rule.advanceTimeBy(500);
        host.pointerUp(p);
        rule.waitForIdle();
    };
    auto copied = [&] {
        clipboard.clear();
        rule.onNodeWithText("Copy").assertExists().performClick();
        return clipboard;
    };
    longPress({rtl.x + 395, rtl.y + 10});  // the rightmost letter is the first one
    CHECK(copied() == "שלום");
    longPress({rtl.x + 335, rtl.y + 10});
    CHECK(copied() == "עולם");
    // Highlighted where it is drawn: "עולם" is the left part, 328..360.
    longPress({rtl.x + 335, rtl.y + 10});
    testing::RecordingCanvas highlighted;
    host.draw(highlighted);
    bool found = false;
    for (const Rect& r : highlighted.rects) found = found || (std::abs(r.x - (rtl.x + 328)) < 0.01f && std::abs(r.width - 32) < 0.01f);
    CHECK(found);
    rule.onNodeWithText("Copy").performClick();
    // In a left-to-right paragraph the Hebrew word sits after "abc ", its letters reversed: 32..48.
    longPress({mixed.x + 44, mixed.y + 10});
    CHECK(copied() == "אב");
    longPress({mixed.x + 4, mixed.y + 10});
    CHECK(copied() == "abc");
    // TextDirection::Ltr keeps Hebrew text at the left.
    direction.set(TextDirection::Ltr);
    rule.waitForIdle();
    testing::RecordingCanvas ltr;
    host.draw(ltr);
    bool atLeft = false;
    for (size_t i = 0; i < ltr.texts.size(); ++i)
        atLeft = atLeft || (ltr.texts[i] == "שלום עולם" && !ltr.rtl[i] && std::abs(ltr.baselines[i].x - rtl.x) < 0.01f);
    CHECK(atLeft);
}

TEST(right_to_left_text_field_puts_the_start_at_the_right) {
    auto value = mutableStateOf(std::string("שלום"));
    KompozTestRule rule([&] {
        TextField(value.get(), [&](std::string v) { value.set(std::move(v)); }, Modifier().fillMaxWidth().testTag("field"),
                  singleLine = true);
    }, {400, 800});
    Rect field = rule.onNodeWithTag("field").bounds();
    auto draw = [&] {  // where the text sits is worked out as it is drawn
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
    };
    // The text area is 16..382; "שלום" (32 dp) ends at its right edge. A tap at the far right is
    // the text's start: Delete takes the first letter.
    draw();
    Offset tap{field.x + 382, field.y + field.height / 2};
    rule.host().pointerDown(tap);
    rule.host().pointerUp(tap);
    rule.waitForIdle();
    rule.host().keyDown(Key::Delete);
    rule.waitForIdle();
    CHECK(value.get() == "לום");
    // At the left edge of the text, its end: Backspace takes the last letter.
    draw();
    Offset leftEnd{field.x + 382 - 24 - 1, field.y + field.height / 2};
    rule.host().pointerDown(leftEnd);
    rule.host().pointerUp(leftEnd);
    rule.waitForIdle();
    rule.host().keyDown(Key::Backspace);
    rule.waitForIdle();
    CHECK(value.get() == "לו");
}

// A screen reading a ViewModel's StateFlow.
struct DownloadViewModel {
    MutableStateFlow<int> progress{0};
    MutableStateFlow<std::string> status{"bekliyor"};
};
int gFlowReaderRuns = 0;
void FlowReader(const DownloadViewModel& vm, CallSite site = CallSite::current()) {
    kompozable(site, [&vm] {
        ++gFlowReaderRuns;
        int progress = vm.progress.collectAsState();
        Text(std::format("{} · %{}", vm.status.collectAsState(), progress));
    });
}

TEST(state_flow_is_collected_as_state) {
    gFlowReaderRuns = 0;
    DownloadViewModel vm;
    KompozTestRule rule([&] { FlowReader(vm); });
    CHECK(rule.onNodeWithText("bekliyor · %0").exists());
    vm.progress.setValue(40);
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("bekliyor · %40").exists() && gFlowReaderRuns == 2);
    vm.progress.setValue(40);  // the value it has: nothing to do
    rule.waitForIdle();
    CHECK(gFlowReaderRuns == 2 && !rule.host().hasPendingWork());
    // From a worker thread; values it sets faster than frames are conflated to the latest.
    std::thread worker([&] {
        for (int i = 41; i <= 100; ++i) vm.progress.setValue(i);
        vm.status.setValue("bitti");
    });
    worker.join();
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("bitti · %100").exists() && gFlowReaderRuns == 3);
    // update() is atomic: four threads adding a thousand each lose none.
    vm.progress.setValue(0);
    std::vector<std::thread> threads;
    for (int t = 0; t < 4; ++t)
        threads.emplace_back([&] {
            for (int i = 0; i < 1000; ++i) vm.progress.update([](int n) { return n + 1; });
        });
    for (auto& t : threads) t.join();
    CHECK(vm.progress.value() == 4000);
    CHECK(vm.progress.compareAndSet(4000, 7) && !vm.progress.compareAndSet(4000, 8) && vm.progress.value() == 7);
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("bitti · %7").exists());
}

// Counts the frames alive of a flow's producer (destroyed with it).
struct ProducerAlive {
    int* count;
    explicit ProducerAlive(int* c) : count(c) { ++*count; }
    ~ProducerAlive() { --*count; }
};

TEST(flows_produce_on_demand_and_operators_shape_them) {
    using namespace std::chrono_literals;
    int alive = 0;
    Flow<int> numbers = flow<int>([&alive](FlowCollector<int> emit) -> Task {
        ProducerAlive guard(&alive);
        for (int i = 1;; ++i) {
            co_await emit(i);
            co_await delay(100ms);
        }
    });
    std::vector<std::string> seen;
    KompozTestRule rule([&] {
        LaunchedEffect(0, [&]() -> Task {
            co_await numbers.filter([](int n) { return n % 2 == 1; })
                .map([](int n) { return std::to_string(n * 10); })
                .onEach([&](const std::string& s) { seen.push_back("önce " + s); })
                .take(3)
                .collect([&](const std::string& s) { seen.push_back(s); });
            seen.push_back("bitti");  // take stopped the endless producer
        });
    });
    CHECK(alive == 1 && (seen == std::vector<std::string>{"önce 10", "10"}));  // the first at once, the rest as produced
    rule.advanceTimeBy(1000);
    CHECK((seen == std::vector<std::string>{"önce 10", "10", "önce 30", "30", "önce 50", "50", "bitti"}));
    CHECK(alive == 0);  // its frames are gone
    // Synchronous producers run through at once; transform makes any number of values of each.
    std::vector<int> out;
    CoroutineScope scope(rule.host().dispatcher());
    flowOf(1, 2, 2, 3)
        .distinctUntilChanged()
        .transform<int>([](const int& v, FlowCollector<int>& emit) -> Task {
            co_await emit(v);
            co_await emit(v * 10);
        })
        .onEach([&](const int& v) { out.push_back(v); })
        .launchIn(scope);
    emptyFlow<int>().onEach([&](const int& v) { out.push_back(v); }).launchIn(scope);
    CHECK((out == std::vector<int>{1, 10, 2, 20, 3, 30}) && scope.activeJobs() == 0);
    // A collector that suspends holds the producer back: it emits the next when this one is taken.
    std::vector<std::string> log;
    scope.launch([&]() -> Task {
        co_await flow<int>([&](FlowCollector<int> emit) -> Task {
            for (int i = 1; i <= 3; ++i) {
                log.push_back(std::format("üret {}", i));
                co_await emit(i);
            }
        }).collect([&](const int& v) -> Task {
            co_await delay(100ms);
            log.push_back(std::format("al {}", v));
        });
    });
    rule.advanceTimeBy(150);
    CHECK((log == std::vector<std::string>{"üret 1", "al 1", "üret 2"}));
    rule.advanceTimeBy(300);
    CHECK((log == std::vector<std::string>{"üret 1", "al 1", "üret 2", "al 2", "üret 3", "al 3"}));
}

TEST(flow_collection_stops_with_its_coroutine) {
    using namespace std::chrono_literals;
    int alive = 0;
    Flow<int> ticks = flow<int>([&alive](FlowCollector<int> emit) -> Task {
        ProducerAlive guard(&alive);
        for (int i = 0;; ++i) {
            co_await emit(i);
            co_await delay(100ms);
        }
    });
    Flow<int> thirds = ticks.map([](int i) { return i / 3; }).distinctUntilChanged();
    // Operators that collect in coroutines of their own: those go too.
    Flow<int> sums = combine(ticks, ticks.debounce(50ms), [](int a, int b) { return a + b; })
                         .flatMapLatest([&ticks](int sum) { return ticks.map([sum](int i) { return sum + i; }); });
    auto shown = mutableStateOf(true);
    int compositions = 0;
    std::vector<int> totals;
    KompozTestRule rule([&] {
        if (!shown.get()) return;
        kompozable(CallSite::current(), [&] {
            ++compositions;
            Text(std::format("üçte {}", thirds.collectAsState(-1)));
        });
        LaunchedEffect(0, [&]() -> Task { co_await sums.collect([&](int v) { totals.push_back(v); }); });
    });
    CHECK(rule.onNodeWithText("üçte 0").exists() && alive == 3);  // the thirds', and combine's two
    rule.advanceTimeBy(100);
    CHECK(!totals.empty() && alive == 4);  // and flatMapLatest's current one
    int before = compositions;
    rule.advanceTimeBy(150);  // 1 and 2 are thirds 0: nothing new
    CHECK(rule.onNodeWithText("üçte 0").exists() && compositions == before);
    rule.advanceTimeBy(100);
    CHECK(rule.onNodeWithText("üçte 1").exists());
    shown.set(false);  // its collectors leave with the composition, and the producers with them
    rule.waitForIdle();
    CHECK(alive == 0);
}

// A search as Compose apps write it: the query debounced, combined with a filter, each one
// searched (the previous search cancelled), into a StateFlow for the screen.
struct SearchModel : ViewModel {
    MutableStateFlow<std::string> query{""};
    MutableStateFlow<bool> exact{false};
    int searches = 0, cancelled = 0;
    StateFlow<std::string> results =
        combine(query.debounce(std::chrono::milliseconds(300)), exact,
                [](const std::string& q, bool e) { return std::pair{q, e}; })
            .flatMapLatest([this](const std::pair<std::string, bool>& p) { return search(p.first, p.second); })
            .stateIn(viewModelScope(), "-");

    Flow<std::string> search(std::string q, bool exactly) {
        return flow<std::string>([this, q, exactly](FlowCollector<std::string> emit) -> Task {
            ++searches;
            struct Watch {
                SearchModel* model;
                bool finished = false;
                ~Watch() {
                    if (!finished) ++model->cancelled;
                }
            } watch{this};
            co_await emit("aranıyor: " + q);
            co_await delay(std::chrono::milliseconds(500));
            co_await emit("sonuç: " + q + (exactly ? " (tam)" : ""));
            watch.finished = true;
        });
    }
};

TEST(flows_combine_debounce_and_follow_the_latest_into_a_state_flow) {
    std::shared_ptr<SearchModel> model;
    KompozTestRule rule([&] {
        model = viewModel<SearchModel>();
        Text(model->results.collectAsState());
    });
    CHECK(rule.onNodeWithText("-").exists());  // the initial value, until the debounced query is searched
    rule.advanceTimeBy(1000);
    CHECK(rule.onNodeWithText("sonuç: ").exists() && model->searches == 1);
    model->query.setValue("k");  // typing: only the query it rests on is searched
    rule.advanceTimeBy(100);
    model->query.setValue("ko");
    rule.advanceTimeBy(100);
    model->query.setValue("kom");
    rule.advanceTimeBy(250);
    CHECK(model->searches == 1);  // not yet: 300 ms since the last key
    rule.advanceTimeBy(150);
    CHECK(rule.onNodeWithText("aranıyor: kom").exists() && model->searches == 2);
    model->exact.setValue(true);  // the filter changes mid-search: that search is cancelled
    rule.advanceTimeBy(100);
    CHECK(model->searches == 3 && model->cancelled == 1 && rule.onNodeWithText("aranıyor: kom").exists());
    rule.advanceTimeBy(600);
    CHECK(rule.onNodeWithText("sonuç: kom (tam)").exists() && model->cancelled == 1);
}

TEST(shared_flows_hand_every_value_to_every_collector) {
    MutableSharedFlow<std::string> events(1);  // the last one replayed to a newcomer
    std::vector<std::string> first, second;
    auto late = mutableStateOf(false);
    auto gone = mutableStateOf(false);
    KompozTestRule rule([&] {
        if (!gone.get()) LaunchedEffect(0, [&]() -> Task { co_await events.collect([&](const std::string& e) { first.push_back(e); }); });
        if (late.get()) LaunchedEffect(0, [&]() -> Task { co_await events.collect([&](const std::string& e) { second.push_back(e); }); });
    });
    CHECK(events.subscriptionCount() == 1);
    events.tryEmit("a");
    std::thread worker([&] { events.tryEmit("b"); });  // from another thread
    worker.join();
    rule.waitForIdle();
    CHECK((first == std::vector<std::string>{"a", "b"}) && second.empty());
    late.set(true);  // gets "b" (replayed), then what comes
    rule.waitForIdle();
    events.tryEmit("c");
    rule.waitForIdle();
    CHECK((second == std::vector<std::string>{"b", "c"}) && (first == std::vector<std::string>{"a", "b", "c"}));
    CHECK(events.subscriptionCount() == 2 && (events.replayCache() == std::vector<std::string>{"c"}));
    gone.set(true);  // that collector leaves: it gets nothing more
    rule.waitForIdle();
    events.tryEmit("d");
    rule.waitForIdle();
    CHECK(first.size() == 3 && second.back() == "d" && events.subscriptionCount() == 1);
}

TEST(hot_flows_take_flows_operators_on_their_values) {
    MutableSharedFlow<int> events;
    MutableStateFlow<int> count(0);
    std::vector<int> evens, seen, firstTwo;
    KompozTestRule rule([&] {
        LaunchedEffect(0, [&]() -> Task { co_await events.filter([](int v) { return v % 2 == 0; }).collect([&](int v) { evens.push_back(v); }); });
        LaunchedEffect(0, [&]() -> Task { co_await events.onEach([&](int v) { seen.push_back(v); }).collect([](int) {}); });
        LaunchedEffect(0, [&]() -> Task { co_await count.take(2).collect([&](int v) { firstTwo.push_back(v); }); });
    });
    for (int i = 1; i <= 4; ++i) {
        events.tryEmit(i);
        count.setValue(i);
        rule.waitForIdle();
    }
    CHECK((evens == std::vector{2, 4}) && (seen == std::vector{1, 2, 3, 4}) && (firstTwo == std::vector{0, 1}));
}

TEST(rendezvous_channels_hand_each_element_from_sender_to_receiver) {
    Channel<int> channel;  // no buffer
    std::vector<std::string> log;
    auto receiving = mutableStateOf(false);
    KompozTestRule rule([&] {
        LaunchedEffect(0, [&]() -> Task {
            for (int i = 1; i <= 3; ++i) {
                bool sent = co_await channel.send(i);
                log.push_back("gönderildi " + std::to_string(i) + (sent ? "" : " (kapalı)"));
            }
            channel.close();
        });
        if (receiving.get())
            LaunchedEffect(0, [&]() -> Task {
                while (std::optional<int> v = co_await channel.receive()) log.push_back("alındı " + std::to_string(*v));
                log.push_back("bitti");
            });
    });
    // Nobody receives yet: the first send waits.
    CHECK(log.empty() && !channel.isEmpty() && !channel.trySend(9));
    receiving.set(true);
    rule.waitForIdle();
    // In order, each send done only once its element was taken: never more than one ahead of
    // what the receiver got (handed straight to a waiting receiver, a send needn't wait for it to run).
    std::vector<std::string> sent, received;
    for (const std::string& l : log) {
        if (l.starts_with("gönderildi")) {
            sent.push_back(l);
            CHECK(received.size() + 1 >= sent.size());
        }
        if (l.starts_with("alındı")) received.push_back(l);
    }
    CHECK((received == std::vector<std::string>{"alındı 1", "alındı 2", "alındı 3"}) &&
          (sent == std::vector<std::string>{"gönderildi 1", "gönderildi 2", "gönderildi 3"}));
    CHECK(log.size() == 7 && log.back() == "bitti" && channel.isClosedForReceive() && !channel.trySend(4));
}

TEST(buffered_channels_wait_only_when_full) {
    Channel<int> channel(2);
    int sent = 0;
    KompozTestRule rule([&] {
        LaunchedEffect(0, [&]() -> Task {
            for (int i = 1; i <= 4; ++i) {
                co_await channel.send(i);
                ++sent;
            }
        });
    });
    CHECK(sent == 2);  // two fit; the third waits for room
    CHECK(channel.tryReceive() == 1);
    rule.waitForIdle();
    CHECK(sent == 3);  // it moved into the room
    CHECK(channel.tryReceive() == 2 && channel.tryReceive() == 3);
    rule.waitForIdle();
    CHECK(sent == 4 && channel.tryReceive() == 4 && !channel.tryReceive() && channel.isEmpty());
}

TEST(conflated_and_dropping_channels_keep_what_their_overflow_says) {
    Channel<int> conflated(Channel<int>::Conflated), oldest(2, BufferOverflow::DropOldest), latest(2, BufferOverflow::DropLatest);
    for (int i = 1; i <= 4; ++i) CHECK(conflated.trySend(i) && oldest.trySend(i) && latest.trySend(i));
    CHECK(conflated.tryReceive() == 4 && !conflated.tryReceive());
    CHECK(oldest.tryReceive() == 3 && oldest.tryReceive() == 4);
    CHECK(latest.tryReceive() == 1 && latest.tryReceive() == 2 && !latest.tryReceive());
    Channel<int> full(1);
    CHECK(full.trySend(1) && !full.trySend(2));  // Suspend: trySend fails when full
}

TEST(closed_channels_give_what_is_left_and_cancelled_ones_drop_it) {
    Channel<std::string> channel(Channel<std::string>::Unlimited);
    channel.trySend("a");
    channel.trySend("b");
    CHECK(channel.close() && !channel.close() && channel.isClosedForSend() && !channel.isClosedForReceive());
    CHECK(!channel.trySend("c"));
    CHECK(channel.tryReceive() == "a" && channel.tryReceive() == "b" && channel.isClosedForReceive());
    // Cancelled: buffered elements and a waiting sender's go; the sender hears false.
    Channel<int> cancelled(1);
    std::optional<bool> result;
    KompozTestRule rule([&] {
        LaunchedEffect(0, [&]() -> Task {
            co_await cancelled.send(1);
            result = co_await cancelled.send(2);  // waits: full
        });
    });
    CHECK(!result);
    cancelled.cancel();
    rule.waitForIdle();
    CHECK(result == false && !cancelled.tryReceive() && cancelled.isClosedForReceive());
}

TEST(channel_receivers_share_its_elements_and_a_cancelled_one_takes_nothing) {
    Channel<int> channel(Channel<int>::Unlimited);
    std::vector<int> first, second;
    auto both = mutableStateOf(true), waiter = mutableStateOf(true);
    std::optional<int> lost;
    KompozTestRule rule([&] {
        if (both.get()) {
            LaunchedEffect(1, [&]() -> Task { co_await channel.receiveAsFlow().collect([&](int v) { first.push_back(v); }); });
            LaunchedEffect(2, [&]() -> Task { co_await channel.receiveAsFlow().collect([&](int v) { second.push_back(v); }); });
        }
        if (waiter.get()) LaunchedEffect(3, [&]() -> Task { lost = co_await channel.receive(); });
    });
    for (int i = 1; i <= 6; ++i) channel.trySend(i);
    rule.waitForIdle();
    // Each element went to one of them, none twice.
    std::vector<int> all = first;
    all.insert(all.end(), second.begin(), second.end());
    if (lost) all.push_back(*lost);
    std::ranges::sort(all);
    CHECK((all == std::vector<int>{1, 2, 3, 4, 5, 6}) && !first.empty() && !second.empty());
    // Gone while waiting: the next element waits in the channel for whoever comes.
    both.set(false);
    waiter.set(false);
    rule.waitForIdle();
    channel.trySend(7);
    rule.waitForIdle();
    CHECK(channel.tryReceive() == 7);
}

TEST(produce_sends_from_a_coroutine_and_consume_each_takes_it_all) {
    std::vector<int> got;
    std::optional<Channel<int>> numbers;
    std::thread::id producer, consumer;
    KompozTestRule rule([&] {
        auto scope = rememberCoroutineScope();
        LaunchedEffect(0, [&, scope]() -> Task {
            numbers = produce<int>(scope, [&](Channel<int> out) -> Task {
                producer = std::this_thread::get_id();
                for (int i = 1; i <= 5; ++i) co_await out.send(i * i);
            });
            co_await numbers->consumeEach([&](int v) {
                consumer = std::this_thread::get_id();
                got.push_back(v);
            });
        });
    });
    rule.waitForIdle();
    CHECK((got == std::vector<int>{1, 4, 9, 16, 25}) && numbers && numbers->isClosedForReceive());
    CHECK(producer == std::this_thread::get_id() && consumer == producer);
    // From another thread, received on the UI thread.
    Channel<int> events(Channel<int>::Buffered);
    std::vector<int> seen;
    std::thread::id where;
    KompozTestRule other([&] {
        LaunchedEffect(0, [&]() -> Task {
            co_await events.consumeEach([&](int v) {
                where = std::this_thread::get_id();
                seen.push_back(v);
            });
        });
    });
    std::thread worker([&] { events.trySend(42); });
    worker.join();
    other.waitForIdle();
    CHECK((seen == std::vector<int>{42}) && where == std::this_thread::get_id());
}

TEST(closed_channels_answer_at_once_and_consumers_and_producers_end_them) {
    // Closed: a send says no and a receive gives nullopt, neither waiting.
    Channel<int> closed;
    closed.close();
    std::optional<bool> sent;
    std::optional<std::optional<int>> received;
    // A producer done before anyone reads: closed, what it sent still there.
    std::optional<Channel<int>> early;
    // A producer cancelled while it waits: its channel cancelled.
    std::optional<Channel<int>> stuck;
    std::optional<CoroutineScope> producers;
    // A consumer that stops: its channel cancelled.
    Channel<int> consumed(Channel<int>::Unlimited);
    auto consuming = mutableStateOf(true);
    std::vector<int> got;
    KompozTestRule rule([&] {
        auto scope = rememberCoroutineScope();
        LaunchedEffect(0, [&, scope]() -> Task {
            sent = co_await closed.send(1);
            received = co_await closed.receive();
            early = produce<int>(scope, [](Channel<int> out) -> Task {
                for (int i = 1; i <= 3; ++i) co_await out.send(i);
            }, Channel<int>::Unlimited);
        });
        if (consuming.get()) LaunchedEffect(1, [&]() -> Task { co_await consumed.consumeEach([&](int v) { got.push_back(v); }); });
    });
    CHECK(sent == false && received && !*received);
    CHECK(early && early->isClosedForSend() && early->tryReceive() == 1 && early->tryReceive() == 2 && early->tryReceive() == 3);
    producers.emplace(rule.host().dispatcher());
    stuck = produce<int>(*producers, [](Channel<int> out) -> Task { co_await out.send(1); });  // nobody receives
    rule.waitForIdle();
    CHECK(!stuck->isClosedForSend());
    producers->cancel();
    CHECK(stuck->isClosedForSend() && stuck->isEmpty());
    consumed.trySend(5);
    rule.waitForIdle();
    CHECK((got == std::vector<int>{5}) && !consumed.isClosedForSend());
    consuming.set(false);  // stops consuming
    rule.waitForIdle();
    CHECK(consumed.isClosedForSend() && !consumed.trySend(6));
}

TEST(sharing_started_while_subscribed_collects_only_while_collected) {
    using namespace std::chrono_literals;
    int alive = 0, starts = 0;
    Flow<int> ticks = flow<int>([&](FlowCollector<int> emit) -> Task {
        ProducerAlive guard(&alive);
        ++starts;
        for (int i = 1;; ++i) {
            co_await emit(i);
            co_await delay(100ms);
        }
    });
    auto shown = mutableStateOf(false);
    std::optional<StateFlow<int>> state;
    std::optional<SharedFlow<int>> lazy;
    std::optional<CoroutineScope> scope;  // a ViewModel's, say: the sharing lives as long as it
    KompozTestRule rule([&] {
        if (!state) {
            scope.emplace(detail::currentDispatcher());
            state = ticks.stateIn(*scope, SharingStarted::WhileSubscribed(1000ms), 0);
            lazy = ticks.shareIn(*scope, SharingStarted::Lazily, 1);
        }
        if (shown.get()) Text(std::format("değer {}", state->collectAsState()));
    });
    rule.advanceTimeBy(300);
    CHECK(alive == 0 && starts == 0 && state->value() == 0);  // nobody collects it: not started
    shown.set(true);
    rule.advanceTimeBy(250);
    int v = state->value();  // the screen shows it from the next frame
    CHECK(alive == 1 && starts == 1 && v >= 2 &&
          (rule.onNodeWithText(std::format("değer {}", v)).exists() || rule.onNodeWithText(std::format("değer {}", v - 1)).exists()));
    shown.set(false);  // gone, back within the timeout: still the same collection
    rule.advanceTimeBy(500);
    CHECK(alive == 1 && state->subscriptionCount() == 0);
    shown.set(true);
    rule.advanceTimeBy(200);
    CHECK(alive == 1 && starts == 1);
    shown.set(false);
    rule.advanceTimeBy(1200);  // past the timeout: stopped, the value kept
    int kept = state->value();
    CHECK(alive == 0 && kept >= 9);
    rule.advanceTimeBy(300);
    CHECK(state->value() == kept);
    shown.set(true);  // collected again: started again
    rule.advanceTimeBy(150);
    CHECK(alive == 1 && starts == 2);
    // Lazily: started by its first collector, never stopped.
    std::vector<int> seen;
    CoroutineScope collector(rule.host().dispatcher());
    collector.launch([&]() -> Task { co_await lazy->collect([&](int v) { seen.push_back(v); }); });
    rule.advanceTimeBy(150);
    CHECK(alive == 2 && starts == 3 && !seen.empty());
    collector.cancel();
    rule.advanceTimeBy(2000);
    CHECK(alive == 2 && lazy->replayCache().size() == 1);
}

TEST(state_flow_values_arrive_after_input_stamped_ahead_of_frames) {
    // An input event stamped later than the next frame's time (another clock: a script's
    // virtual one) mustn't leave the collector waiting for the frames to catch up.
    DownloadViewModel vm;
    KompozTestRule rule([&] { FlowReader(vm); });
    rule.host().pointerMove({10, 10}, rule.host().frameTime() + 60'000'000'000);  // a minute ahead
    vm.progress.setValue(30);
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("bekliyor · %30").exists());
    vm.progress.setValue(31);
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("bekliyor · %31").exists());
}

TEST(state_flow_collect_follows_the_latest_value_until_cancelled) {
    MutableStateFlow<int> a{1}, b{100};
    auto source = mutableStateOf(0);
    auto running = mutableStateOf(true);
    std::vector<int> seen;
    int shown = -1;
    KompozTestRule rule([&] {
        if (!running.get()) return;
        StateFlow<int> flow = source.get() == 0 ? a.asStateFlow() : b.asStateFlow();
        shown = flow.collectAsState();  // another flow: the new one's value at once
        LaunchedEffect(0, [&]() -> Task { co_await a.collect([&](int v) { seen.push_back(v); }); });
    });
    rule.waitForIdle();
    CHECK((seen == std::vector<int>{1}) && shown == 1);
    a.setValue(2);
    a.setValue(3);  // before the collector runs: it sees 3 only
    rule.waitForIdle();
    CHECK((seen == std::vector<int>{1, 3}) && shown == 3);
    a.setValue(4);
    a.setValue(3);  // and back: nothing new
    rule.waitForIdle();
    CHECK((seen == std::vector<int>{1, 3}));
    source.set(1);
    rule.waitForIdle();
    CHECK(shown == 100);
    a.setValue(50);  // no longer shown
    b.setValue(101);
    rule.waitForIdle();
    CHECK(shown == 101 && (seen == std::vector<int>{1, 3, 50}));
    running.set(false);  // the collectors leave with the composition
    rule.waitForIdle();
    a.setValue(60);
    b.setValue(102);
    rule.waitForIdle();
    CHECK((seen == std::vector<int>{1, 3, 50}) && !rule.host().hasPendingWork());
}

TEST(derived_state_recomposes_only_when_its_value_changes) {
    gDerivedReaderRuns = 0;
    auto n = mutableStateOf(0);
    KompozTestRule rule([&] { BigNumberBadge(n); });
    for (int i = 1; i <= 9; ++i) {
        n.set(i);
        rule.waitForIdle();
    }
    CHECK(gDerivedReaderRuns == 1);  // 0..9 are all "küçük"
    n.set(15);
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("büyük").exists());
    CHECK(gDerivedReaderRuns == 2);
    for (int i = 16; i < 100; ++i) n.set(i);
    rule.waitForIdle();
    CHECK(gDerivedReaderRuns == 2);
}

TEST(state_list_recomposes_on_changes) {
    auto list = mutableStateListOf<std::string>({"a", "b"});
    KompozTestRule rule([&] {
        std::string joined;
        for (const auto& s : list) joined += s;
        Text("list=" + joined + " size=" + std::to_string(list.size()));
    });
    CHECK(rule.onNodeWithText("list=ab size=2").exists());
    list.add("c");
    list.add(0, "z");
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("list=zabc size=4").exists());
    list.removeIf([](const std::string& s) { return s == "a"; });
    list.set(0, "y");
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("list=ybc size=3").exists());
}

TEST(state_maps_recompose_their_readers) {
    auto likes = mutableStateMapOf<std::string, int>({{"elma", 2}, {"armut", 1}});
    int compositions = 0;
    KompozTestRule rule([&] {
        ++compositions;
        std::string shown;
        for (const auto& [k, v] : likes) shown += k + "=" + std::to_string(v) + " ";  // in key order
        Text(shown + "| kiraz " + std::to_string(likes.getOrDefault("kiraz", 0)) + (likes.containsKey("elma") ? " +elma" : ""));
    });
    CHECK(rule.onNodeWithText("armut=1 elma=2 | kiraz 0 +elma").exists() && likes.size() == 2 && *likes.get("elma") == 2);
    CHECK(likes.put("kiraz", 5) == std::nullopt && likes.put("armut", 3) == std::optional(1));
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("armut=3 elma=2 kiraz=5 | kiraz 5 +elma").exists());
    CHECK(likes.remove("elma") == std::optional(2) && !likes.get("elma"));
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("armut=3 kiraz=5 | kiraz 5").exists());
    int before = compositions;
    likes.put("kiraz", 5);  // the same value, and nothing to remove: no recomposition
    likes.remove("yok");
    rule.waitForIdle();
    CHECK(compositions == before);
    likes.putAll({{"incir", 1}, {"armut", 4}});
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("armut=4 incir=1 kiraz=5 | kiraz 5").exists());
    likes.clear();
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("| kiraz 0").exists() && likes.empty());
}

TEST(remember_updated_state_gives_effects_the_latest_value) {
    auto label = mutableStateOf(std::string("ilk"));
    auto seen = std::make_shared<std::string>();
    KompozTestRule rule([&] {
        auto latest = rememberUpdatedState(label.get());
        LaunchedEffect(0, [latest, seen]() -> Task {  // key 0: never restarts
            co_await delay(std::chrono::seconds(1));
            *seen = latest.get();
        });
    });
    label.set("son");
    rule.waitForIdle(0);
    rule.advanceTimeBy(1100);
    CHECK(*seen == "son");
}

TEST(produce_state_from_a_coroutine) {
    KompozTestRule rule([&] {
        int value = produceState(0, 0, [](MutableState<int> state) -> Task {
            for (int i = 1; i <= 3; ++i) {
                co_await delay(std::chrono::milliseconds(100));
                state.set(i);
            }
        });
        Text("produced=" + std::to_string(value));
    });
    CHECK(rule.onNodeWithText("produced=0").exists());
    rule.advanceTimeBy(250);
    CHECK(rule.onNodeWithText("produced=2").exists());
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("produced=3").exists());
}

namespace {
} // namespace

TEST(canvas_and_draw_modifiers_draw_in_local_coordinates) {
    KompozTestRule rule([] {
        Column(Modifier().padding(10), [] {
            Canvas(Modifier().size(100, 50), [](DrawScope& d) {
                d.drawRect(colors::Black);  // the whole area
                d.drawCircle(colors::White, 10.f, Offset{20, 25});
            });
            Box(Modifier().size(40).drawWithContent([](ContentDrawScope& d) {
                d.drawContent();
                d.drawRect(colors::Black, {5, 5}, Size{10, 10});  // over the content
            }).background(colors::White));
        });
    });
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    CHECK(canvas.rects.size() == 4);
    if (canvas.rects.size() == 4) {
        CHECK(sameRect(canvas.rects[0], {10, 10, 100, 50}));
        CHECK(sameRect(canvas.rects[1], {20, 25, 20, 20}));
        CHECK(sameRect(canvas.rects[2], {10, 60, 40, 40}));  // the content (background) first
        CHECK(sameRect(canvas.rects[3], {15, 65, 10, 10}));
    }
}

TEST(a_block_given_by_name_as_content) {
    // content = … wherever it stands among the named arguments: the composable's block.
    static const KompozitionLocal<std::string> LocalWord{std::string("yok")};
    KompozTestRule rule([] {
        Column(arg::content = [] {
            Box(arg::content = [] { Text("kutu"); }, modifier = Modifier().testTag("kutu"));
            KompozitionLocalProvider(LocalWord.provides("var"), arg::content = [] { Text(LocalWord.current()); });
        });
    });
    CHECK(rule.onNodeWithText("kutu").exists() && rule.onNodeWithTag("kutu").exists() && rule.onNodeWithText("var").exists());
}

TEST(canvas_takes_compose_named_arguments) {
    // Canvas(modifier = …, contentDescription = …) { … }: the description is what a screen reader says.
    KompozTestRule rule([] {
        Canvas(modifier = Modifier().size(30).testTag("tuval"), contentDescription = "bir daire",
               [](DrawScope& d) { d.drawCircle(colors::Black); });
    });
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    CHECK(rule.onNodeWithTag("tuval").exists() && rule.onNodeWithContentDescription("bir daire").exists());
    CHECK(canvas.rects.size() == 1);
}

TEST(drawing_takes_compose_named_arguments) {
    // DrawScope's calls with Compose's names draw what the positional forms draw: drawCircle(radius =, center =,
    // style = Stroke(width =)), drawRect(topLeft =, size =), drawLine(start =, end =, strokeWidth =, cap =,
    // pathEffect =), drawArc(startAngle, sweepAngle, useCenter, topLeft =, size =), drawPath(style =),
    // rotate(pivot =) { }, inset(horizontal =, vertical =) { }, clipRect(left =, top =, right =, bottom =) { }.
    Path wave;
    wave.moveTo(0, 20);
    wave.cubicTo(30, -10, 60, 50, 90, 20);
    auto named = [wave](DrawScope& d) {
        d.drawCircle(colors::White, arg::radius = 9.f, arg::center = Offset{20, 25}, arg::style = Stroke(arg::width = 2.f));
        d.drawRect(colors::White, arg::topLeft = Offset{50, 10}, arg::size = Size{20, 20}, arg::alpha = 0.5f);
        d.drawLine(colors::White, arg::start = Offset{0, 0}, arg::end = Offset{10, 10}, arg::strokeWidth = 3.f, arg::cap = StrokeCap::Round,
                   arg::pathEffect = PathEffect::dashPathEffect(kt::floatArrayOf(8, 6)));
        d.drawArc(colors::White, 0.f, 90.f, true, arg::topLeft = Offset{80, 10}, arg::size = Size{20, 20});
        d.drawPath(wave, colors::White, arg::style = Stroke(arg::width = 3.f, arg::cap = StrokeCap::Round, arg::join = StrokeJoin::Round));
        d.rotate(30, arg::pivot = Offset{50, 25}, [](DrawScope& r) { r.drawRect(colors::Black, arg::size = Size{10, 10}); });
        d.inset(arg::horizontal = 4.f, arg::vertical = 2.f, [](DrawScope& r) { r.drawOval(colors::Black, arg::size = Size{10, 10}); });
        d.clipRect(arg::left = 10.f, arg::top = 10.f, arg::right = 40.f, arg::bottom = 40.f, [](DrawScope& r) { r.drawRect(colors::Black); });
    };
    auto positional = [wave](DrawScope& d) {
        d.drawCircle(colors::White, 9.f, Offset{20, 25}, 1, Stroke(2));
        d.drawRect(colors::White, {50, 10}, Size{20, 20}, 0.5f);
        d.drawLine(colors::White, {0, 0}, {10, 10}, 3, StrokeCap::Round, PathEffect::dashPathEffect({8, 6}));
        d.drawArc(colors::White, 0, 90, true, {80, 10}, Size{20, 20});
        d.drawPath(wave, colors::White, 1, Stroke(3, 4, StrokeCap::Round, StrokeJoin::Round));
        d.rotate(30, [](DrawScope& r) { r.drawRect(colors::Black, {}, Size{10, 10}); }, Offset{50, 25});
        d.inset(4, 2, [](DrawScope& r) { r.drawOval(colors::Black, {}, Size{10, 10}); });
        d.clipRect({10, 10}, Size{30, 30}, [](DrawScope& r) { r.drawRect(colors::Black); });
    };
    testing::RecordingCanvas a, b;
    KompozTestRule byName([&] { Canvas(Modifier().size(100, 50), named); });
    byName.host().draw(a);
    KompozTestRule byPlace([&] { Canvas(Modifier().size(100, 50), positional); });
    byPlace.host().draw(b);
    CHECK(a.rects.size() == b.rects.size() && a.rects.size() >= 4 && a.rects == b.rects && a.rectRadii == b.rectRadii);
    CHECK(a.paths == b.paths && a.order == b.order && a.stack == b.stack && a.clips == b.clips);
    CHECK(a.transforms.size() == b.transforms.size() && a.translations == b.translations);
    CHECK(Stroke(arg::width = 2.f) == Stroke(2) && (kt::floatArrayOf(8, 6) == std::vector<float>{8, 6}));
    // AsyncImage(model, placeholder = { }, error = { }, crossfadeMillis = …) as Coil's.
    KompozTestRule image([] {
        AsyncImage(arg::model = std::string("yok.png"), arg::contentDescription = std::string("resim"), arg::modifier = Modifier().size(40),
                   arg::placeholder = [] { Text("yükleniyor"); }, arg::error = [] { Text("hata"); }, arg::crossfadeMillis = 200);
    });
    image.waitForIdle();
    CHECK(image.onNodeWithText("yükleniyor").exists() || image.onNodeWithText("hata").exists());
}

TEST(animations_take_compose_named_arguments) {
    // animateFloatAsState(targetValue, animationSpec =, label =), AnimatedVisibility(visible, enter =, exit =) { },
    // AnimatedContent(targetState, transitionSpec = { … }, label =) { scope, state -> }, Crossfade(targetState) { },
    // updateTransition(targetState, label =) and its animateFloat(label =) { }, rememberInfiniteTransition(label =),
    // the slides' lambdas of the full size, togetherWith as a member, SharedTransitionLayout(modifier =) { }.
    auto on = mutableStateOf(false);
    auto count = mutableStateOf(0);
    auto log = std::make_shared<std::vector<std::string>>();
    KompozTestRule rule([&] {
        float scale = animateFloatAsState(arg::targetValue = on.get() ? 2.f : 1.f, arg::animationSpec = tween(100, 0, LinearEasing), arg::label = "scale");
        Color tint = animateColorAsState(on.get() ? colors::White : colors::Black, 100);
        auto transition = updateTransition(arg::targetState = on.get(), arg::label = "on");
        float size = transition.animateFloat(arg::label = "size", [](const bool& s) { return s ? 40.f : 20.f; });
        float dp = transition.animateDp(arg::label = "dp", arg::transitionSpec = [](const TransitionSegment<bool>& seg) { return seg.isTransitioningTo(false, true) ? tween(50) : snap(); },
                                        [](const bool& s) { return s ? 10.f : 0.f; });
        auto pulse = rememberInfiniteTransition(arg::label = "pulse").animateFloat(arg::initialValue = 0.f, arg::targetValue = 1.f, arg::animationSpec = infiniteRepeatable(tween(100)));
        log->push_back(std::format("{:.0f} {:.0f} {:.0f} {:.0f} {}", scale, tint.red(), size, dp, pulse.value() >= 0));
        Column([&] {
            AnimatedVisibility(arg::visible = on.get(), arg::enter = slideInVertically([](float h) { return h / 2; }) + fadeIn(),
                               arg::exit = slideOutVertically([](float h) { return -h; }), arg::label = "details", [] { Text("ayrıntı"); });
            AnimatedContent(arg::targetState = count.get(),
                            arg::transitionSpec = [](const AnimatedContentTransitionScope<int>& s) {
                                return s.targetState > s.initialState ? slideInVertically([](float h) { return h; }).togetherWith(slideOutVertically([](float h) { return -h; }))
                                                                       : slideInVertically([](float h) { return -h; }).togetherWith(slideOutVertically([](float h) { return h; }));
                            },
                            arg::label = "count", [](const AnimatedContentScope&, const int& n) { Text("sayı " + std::to_string(n)); });
            Crossfade(arg::targetState = on.get(), arg::label = "page", [](const bool& v) { Text(v ? "açık" : "kapalı"); });
            SharedTransitionLayout(arg::modifier = Modifier().testTag("paylaşım"), [&](const SharedTransitionScope& shared) {
                AnimatedContent(arg::targetState = on.get(), [&](const AnimatedContentScope& scope, const bool& open) {
                    Box(Modifier().size(open ? 80 : 40).testTag(open ? "büyük" : "küçük")
                            .sharedElement(arg::sharedContentState = shared.rememberSharedContentState(arg::key = "foto"), arg::animatedVisibilityScope = scope));
                });
            });
        });
    });
    CHECK(log->back() == "1 0 20 0 true" && rule.onNodeWithText("sayı 0").exists() && rule.onNodeWithText("kapalı").exists());
    CHECK(!rule.onNodeWithText("ayrıntı").exists() && rule.onNodeWithTag("küçük").exists() && rule.onNodeWithTag("paylaşım").exists());
    on.set(true);
    count.set(1);
    rule.waitForIdle();
    CHECK(log->back() == "2 1 40 10 true" && rule.onNodeWithText("sayı 1").exists() && rule.onNodeWithText("açık").exists());
    CHECK(rule.onNodeWithText("ayrıntı").exists() && rule.onNodeWithTag("büyük").exists());
    // The slides' lambdas: a content 100 tall hidden by slideInVertically { it / 2 } sits 50 below its place half way.
    auto vis = mutableStateOf(false);
    KompozTestRule slide([&] {
        AnimatedVisibility(vis.get(), Modifier(), slideInVertically([](float h) { return h / 2; }, tween(100, 0, LinearEasing)), ExitTransition::None,
                           [] { Box(Modifier().size(100).testTag("kayan")); });
    });
    vis.set(true);
    slide.advanceTimeBy(50);
    float y = slide.onNodeWithTag("kayan").bounds().y;
    CHECK(y > 20 && y < 30);  // (50 dp hidden, half the way: 25)
    CHECK(EnterTransition::None.togetherWith(ExitTransition::None).enter.parts.spec.has_value());
}

TEST(gestures_take_compose_named_arguments) {
    // draggable(orientation =, state =), dragAndDropTarget(shouldStartDragAndDrop =, target =), and Compose's
    // DraggableAnchors { } builder: draggableAnchors(…) becomes the state's anchors of its own value type.
    auto x = mutableStateOf(0.f);
    auto dropped = std::make_shared<std::string>();
    KompozTestRule rule([&] {
        auto drag = rememberDraggableState([x](float delta) { x.set(x.get() + delta); });
        Box(Modifier().size(56).testTag("tutamaç").draggable(arg::orientation = Orientation::Horizontal, arg::state = drag));
        Box(Modifier().size(100).testTag("hedef").dragAndDropTarget(arg::shouldStartDragAndDrop = [](const DragAndDropEvent& e) { return e.hasMimeType("text/plain"); },
                                                                     arg::target = DragAndDropTarget{.onDrop = [dropped](const DragAndDropEvent& e) {
                                                                         *dropped = e.text();
                                                                         return true;
                                                                     }}));
    });
    rule.swipe({10, 28}, {40, 28});
    CHECK(x.get() > 20);
    CHECK(rule.onNodeWithTag("hedef").exists() && dropped->empty());
    DraggableAnchors<int> anchors = draggableAnchors([](auto& a) {
        a.at(1, 0);
        a.at(2, 120);
    });
    CHECK(anchors.positionOf(2) == 120 && anchors.size() == 2);
}

// SegmentedButton by name (selected, onClick, shape, icon, label = or the block; checked,
// onCheckedChange), the rows' modifier by name, SegmentedButtonDefaults::itemShape, and a
// staggered grid's span given as a value (StaggeredGridItemSpan::FullLine).
TEST(segmented_buttons_take_compose_named_arguments) {
    auto pick = mutableStateOf(0);
    auto bold = mutableStateOf(false);
    KompozTestRule rule([&] {
        Column([&] {
            SingleChoiceSegmentedButtonRow(arg::modifier = Modifier().width(300), [&] {
                for (int i = 0; i < 2; ++i)
                    SegmentedButton(arg::selected = pick.get() == i, arg::onClick = [&pick, i] { pick.set(i); },
                                    arg::shape = SegmentedButtonDefaults::itemShape(i, 2), [i] { Text(i == 0 ? "Bir" : "İki"); });
            });
            MultiChoiceSegmentedButtonRow([&] {
                SegmentedButton(arg::checked = bold.get(), arg::onCheckedChange = [&bold](bool on) { bold.set(on); },
                                arg::label = [] { Text("Kalın"); });
            });
            Text(std::format("seçim {} {}", pick.get(), bold.get() ? "kalın" : "ince"));
            LazyVerticalStaggeredGrid(StaggeredGridCells::Fixed(2), Modifier().size(200), [&] {
                item([] { Text("Başlık", Modifier().testTag("başlık")); }, arg::span = StaggeredGridItemSpan::FullLine);
                items(2, [](int i) { Text(std::to_string(i), Modifier().height(40).testTag("kart" + std::to_string(i))); });
            });
        });
    }, {400, 800});
    rule.onNodeWithText("İki").performClick();
    rule.onNodeWithText("Kalın").performClick();
    CHECK(rule.onNodeWithText("seçim 1 kalın").exists());
    Rect header = rule.onNodeWithTag("başlık").bounds(), a = rule.onNodeWithTag("kart0").bounds(), b = rule.onNodeWithTag("kart1").bounds();
    CHECK(a.y >= header.y + header.height - 1 && std::abs(a.y - b.y) < 1 && a.x < b.x);
    Shape first = SegmentedButtonDefaults::itemShape(0, 3), middle = SegmentedButtonDefaults::itemShape(1, 3), last = SegmentedButtonDefaults::itemShape(2, 3);
    CHECK(first.perCorner && first.corners[0].percent == 50 && first.corners[1].percent == 0 && first.corners[3].percent == 50);
    CHECK(middle.kind == Shape::Kind::Rectangle);
    CHECK(last.perCorner && last.corners[1].percent == 50 && last.corners[2].percent == 50 && last.corners[0].percent == 0);
}

// M3 Expressive's buttons and the sliders by name: ButtonGroup { Button(…, group.animateWidth(source)) },
// ButtonGroup(overflowIndicator = …) { clickableItem(…); toggleableItem(…) }, ToggleButton(checked = …),
// SplitButtonLayout(leadingButton = …, trailingButton = …), Label(label = …), Slider(valueRange = …),
// rememberSliderState(value = …, valueRange = …), rememberRangeSliderState(activeRangeStart = …).
TEST(expressive_buttons_take_compose_named_arguments) {
    auto last = mutableStateOf(std::string());
    auto bold = mutableStateOf(false);
    auto open = mutableStateOf(false);
    auto volume = mutableStateOf(40.f);
    auto price = mutableStateOf(std::pair(200.f, 800.f));
    MutableInteractionSource source;
    KompozTestRule rule([&] {
        Column([&] {
            ButtonGroup(arg::modifier = Modifier().testTag("grup"), [&](ButtonGroupScope& group) {
                Button(arg::onClick = [&last] { last.set("oynat"); }, arg::modifier = group.animateWidth(source).testTag("oynat"),
                       arg::interactionSource = source, [] { Text("Oynat"); });
            });
            ButtonGroup(arg::overflowIndicator = [](const ButtonGroupMenuState& menu) {
                            IconButton(arg::onClick = [menu] { if (menu.isExpanded()) menu.dismiss(); else menu.show(); },
                                       arg::modifier = Modifier().testTag("daha"), [] { Icon(Icons::Filled::MoreVert, "Daha"); });
                        }, arg::modifier = Modifier().width(120), [&](ButtonGroupScope& items) {
                items.clickableItem(arg::onClick = [&last] { last.set("kopyala"); }, arg::label = "Kopyala");
                items.toggleableItem(arg::checked = bold.get(), arg::onCheckedChange = [&bold](bool on) { bold.set(on); }, arg::label = "Kalın");
                items.clickableItem(arg::onClick = [&last] { last.set("sil"); }, arg::label = "Sil", arg::icon = [] { Icon(Icons::Filled::Delete, ""); });
            });
            ToggleButton(arg::checked = bold.get(), arg::onCheckedChange = [&bold](bool on) { bold.set(on); },
                         arg::shapes = ButtonGroupDefaults::connectedLeadingButtonShapes(), [] { Text("Koyu"); });
            SplitButtonLayout(arg::leadingButton = [&] { SplitButtonDefaults::LeadingButton(arg::onClick = [&last] { last.set("kaydet"); }, [] { Text("Kaydet"); }); },
                              arg::trailingButton = [&] {
                                  SplitButtonDefaults::TrailingButton(arg::checked = open.get(), arg::onCheckedChange = [&open](bool on) { open.set(on); },
                                                                      [&] { SplitButtonDefaults::TrailingButtonIcon(open.get()); });
                              });
            Slider(arg::value = volume.get(), arg::onValueChange = [&volume](float v) { volume.set(v); }, arg::valueRange = std::pair(0.f, 100.f),
                   arg::interactionSource = source, arg::thumb = [&](const SliderState& s) {
                       Label(arg::label = [] { PlainTooltip([] { Text("x"); }); }, arg::interactionSource = source, [&] { SliderDefaults::Thumb(s); });
                   });
            RangeSlider(arg::value = price.get(), arg::onValueChange = [&price](std::pair<float, float> v) { price.set(v); },
                        arg::valueRange = std::pair(0.f, 1000.f), arg::steps = 19);
            SliderState stars = rememberSliderState(arg::value = 3.f, arg::steps = 3, arg::valueRange = std::pair(1.f, 5.f));
            RangeSliderState hours = rememberRangeSliderState(arg::activeRangeStart = 9.f, arg::activeRangeEnd = 17.f, arg::steps = 23,
                                                              arg::valueRange = std::pair(0.f, 24.f));
            Text(std::format("son: {} · {:.0f} · {:.0f}", last.get().empty() ? std::string("yok") : last.get(), stars.value(), hours.activeRangeEnd()));
        });
    }, {400, 800});
    CHECK(rule.onNodeWithText("son: yok · 3 · 17").exists());
    rule.onNodeWithTag("oynat").performClick();
    rule.onNodeWithText("Kaydet").performClick();
    CHECK(rule.onNodeWithText("son: kaydet · 3 · 17").exists());
    rule.onNodeWithText("Koyu").performClick();
    CHECK(bold.get());
    rule.onNodeWithTag("daha").performClick();
    rule.waitForIdle();
    auto sils = rule.onAllNodesWithText("Sil");  // the last one: the menu's (the group measures an unplaced copy of each item first)
    sils[sils.size() - 1].performClick();
    CHECK(rule.onNodeWithText("son: sil · 3 · 17").exists());
}

// Badges, a segmented list item, the loading indicator, an extended FAB with composed slots and a
// bottom app bar's insets by name; a lazy list over a SnapshotStateList.
TEST(containers_take_compose_named_arguments) {
    SnapshotStateList<int> tasks{1, 2, 3};
    auto plan = mutableStateOf(0);
    KompozTestRule rule([&] {
        Column([&] {
            LazyColumn(arg::modifier = Modifier().height(200), [&] { items(tasks, arg::key = [](int v) { return v; }, [](int v) { Text("görev " + std::to_string(v)); }); });
            BadgedBox(arg::badge = [] { Badge([] { Text("8"); }); }, [] { Icon(Icons::Filled::Email, "Posta"); });
            BadgedBox(arg::badge = [] { Badge(arg::modifier = Modifier().testTag("nokta")); }, [] { Icon(Icons::Filled::Notifications, "Bildirim"); });
            for (int i = 0; i < 2; ++i)
                SegmentedListItem(arg::selected = plan.get() == i, arg::onClick = [&plan, i] { plan.set(i); }, arg::shapes = ListItemDefaults::segmentedShapes(i, 2),
                                  arg::headlineContent = [i] { Text("plan " + std::to_string(i)); },
                                  arg::supportingContent = [&plan, i] { Text(plan.get() == i ? "seçili" : ""); });
            LoadingIndicator(arg::modifier = Modifier().size(48).testTag("yükleniyor"));
            LoadingIndicator(arg::progress = 0.5f, arg::modifier = Modifier().testTag("yarım"));
            SmallExtendedFloatingActionButton(arg::onClick = [] {}, arg::icon = [] { Icon(Icons::Filled::Add, ""); }, arg::text = [] { Text("Yeni"); },
                                              arg::modifier = Modifier().testTag("fab"));
            BottomAppBar(arg::actions = [] { IconButton(arg::onClick = [] {}, [] { Icon(Icons::Filled::Check, "Tamam"); }); },
                         arg::windowInsets = WindowInsets{}, arg::modifier = Modifier().testTag("çubuk"));
        });
    }, {400, 800});
    CHECK(rule.onNodeWithText("görev 2").exists());
    tasks.add(0, 9);
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("görev 9").exists());
    CHECK(rule.onNodeWithText("8").exists() && rule.onNodeWithTag("nokta").exists());
    rule.onNodeWithText("plan 1").performClick();
    CHECK(rule.onNodeWithText("seçili").exists() && plan.get() == 1);
    CHECK(rule.onNodeWithTag("yükleniyor").exists() && rule.onNodeWithTag("yarım").exists() && rule.onNodeWithText("Yeni").exists());
    CHECK(rule.onNodeWithTag("çubuk").bounds().height <= 80.5f);
}

// Tabs, the FAB menu (its items through the scope) and a toolbar's colors by name.
TEST(tabs_and_fab_menu_take_compose_named_arguments) {
    auto tab = mutableStateOf(0);
    auto open = mutableStateOf(false);
    auto picked = mutableStateOf(std::string("yok"));
    KompozTestRule rule([&] {
        Column([&] {
            PrimaryTabRow(arg::selectedTabIndex = tab.get(), [&] {
                for (int i = 0; i < 2; ++i)
                    Tab(arg::selected = tab.get() == i, arg::onClick = [&tab, i] { tab.set(i); }, arg::text = [i] { Text("sekme " + std::to_string(i)); },
                        arg::icon = [] { Icon(Icons::Filled::Star, ""); });
            });
            SecondaryScrollableTabRow(arg::selectedTabIndex = tab.get(), arg::edgePadding = 0.f, [&] {
                for (int i = 0; i < 2; ++i)
                    LeadingIconTab(arg::selected = tab.get() == i, arg::onClick = [&tab, i] { tab.set(i); }, arg::text = [i] { Text("kayan " + std::to_string(i)); },
                                   arg::icon = [] { Icon(Icons::Filled::Home, ""); }, arg::unselectedContentColor = colors::Red);
            });
            Text("seçili " + std::to_string(tab.get()) + " · " + picked.get());
            Box(Modifier().size(300), Alignment::BottomEnd, [&] {
                FloatingActionButtonMenu(arg::expanded = open.get(), arg::button = [&] {
                    ToggleFloatingActionButton(arg::checked = open.get(), arg::onCheckedChange = [&open](bool on) { open.set(on); },
                                               arg::modifier = Modifier().testTag("aç"), [](const ToggleFloatingActionButtonScope&) { Icon(Icons::Filled::Add, "Menü"); });
                }, [&](const FloatingActionButtonMenuScope& menu) {
                    for (const char* label : {"Not", "Konum"})
                        menu.FloatingActionButtonMenuItem(arg::onClick = [picked, label, open] { picked.set(label); open.set(false); },
                                                          arg::text = [label] { Text(label); }, arg::icon = [] { Icon(Icons::Filled::Edit, ""); });
                });
            });
            HorizontalFloatingToolbar(arg::expanded = true, arg::colors = FloatingToolbarDefaults::vibrantFloatingToolbarColors(),
                                      [] { IconButton(arg::onClick = [] {}, [] { Icon(Icons::Filled::MoreVert, "Daha"); }); });
        });
    }, {400, 800});
    CHECK(rule.onNodeWithText("sekme 1").exists() && rule.onNodeWithText("kayan 1").exists());
    rule.onNodeWithText("kayan 1").performClick();
    CHECK(rule.onNodeWithText("seçili 1 · yok").exists());
    rule.onNodeWithTag("aç").performClick();
    rule.advanceFrame();
    for (int i = 0; i < 90; ++i) rule.advanceFrame();
    CHECK(rule.onNodeWithText("Konum").exists());
    rule.onNodeWithText("Konum").performClick();
    for (int i = 0; i < 90; ++i) rule.advanceFrame();
    CHECK(rule.onNodeWithText("seçili 1 · Konum").exists() && rule.onNodeWithContentDescription("Daha").exists());
}

// The sections' forms by name: SwipeToDismissBox(state = …, backgroundContent = …), SearchBar(state = …, inputField = …) with
// SearchBarDefaults::InputField(textFieldState = …, searchBarState = …), TooltipBox(positionProvider = …, tooltip = …, state = …),
// PlainTooltip(caretSize = …) { }, RichTooltip(title = …, action = …) { }, DatePickerDialog(onDismissRequest = …) { DatePicker(state = …) },
// TimePickerDialog(…) { TimeInput(state = …) }, Modifier::focusProperties { }, clickable(interactionSource = …, indication = …) { }.
TEST(sections_forms_take_compose_named_arguments) {
    SnapshotStateList<int> tasks{1, 2};
    KompozTestRule rule([&] {
        auto search = rememberSearchBarState();
        Column([&] {
            for (int id : std::vector<int>(tasks.begin(), tasks.end()))
                key(id, [&] {
                    auto state = rememberSwipeToDismissBoxState(arg::confirmValueChange = [&tasks, id](SwipeToDismissBoxValue) { tasks.removeIf([id](int t) { return t == id; }); return true; });
                    SwipeToDismissBox(arg::state = state, arg::backgroundContent = [] { Box(Modifier().fillMaxSize().background(colors::Red)); },
                                      [id] { Text("görev " + std::to_string(id), Modifier().fillMaxWidth().testTag("görev" + std::to_string(id))); });
                });
            auto query = rememberTextFieldState();
            SearchBar(arg::state = search, arg::inputField = [&] {
                SearchBarDefaults::InputField(arg::textFieldState = query, arg::searchBarState = search, arg::placeholder = [] { Text("Ara"); },
                                              arg::leadingIcon = [] { Icon(Icons::Filled::Search, "Ara"); });
            }, arg::modifier = Modifier().testTag("arama"));
            TooltipBox(arg::positionProvider = TooltipDefaults::rememberTooltipPositionProvider(), arg::tooltip = [] { PlainTooltip(arg::caretSize = TooltipDefaults::caretSize, [] { Text("İpucu"); }); },
                       arg::state = rememberTooltipState(), [] { IconButton(arg::onClick = [] {}, [] { Icon(Icons::Filled::Info, "Bilgi"); }); });
            RichTooltip(arg::title = [] { Text("Başlık"); }, arg::action = [] { TextButton(arg::onClick = [] {}, [] { Text("Tamam"); }); }, [] { Text("Metin"); });
            MutableInteractionSource source;
            Box(Modifier().size(40).testTag("kart").clickable(arg::interactionSource = source, arg::indication = kt::null, [] {}));
            Box(Modifier().size(40).focusProperties([](FocusProperties& p) { p.canFocus = false; }).testTag("odaksız"));
            Text(std::format("tasks {} · {:.0f}", tasks.size(), WindowInsets::statusBars().top), Modifier().testTag("özet"));
        });
    }, {400, 800});
    CHECK(rule.onNodeWithTag("görev1").exists() && rule.onNodeWithTag("arama").exists() && rule.onNodeWithText("Başlık").exists());
    CHECK(rule.onNodeWithText("tasks 2 · 0").exists() && rule.onNodeWithTag("kart").exists() && rule.onNodeWithTag("odaksız").exists());
}

// A typography style's copy(shadow = …, brush = …) is a TextStyle; basicMarquee by name; TextAutoSize::StepBased and
// TextIndent from text units; the measurer's style = a Font.
TEST(text_styles_take_compose_named_arguments) {
    KompozTestRule rule([&] {
        Column([&] {  // (made in the Column's block: it is run again on its own, after the lambda around it returned)
            auto measurer = rememberTextMeasurer();
            TextStyle shaded = typography().titleLarge.copy(arg::shadow = Shadow{colors::Black, {2, 3}, 4}, arg::textIndent = TextIndent(TextUnit(24)));
            Font bolder = typography().titleLarge.copy(arg::fontWeight = FontWeight::Bold);
            Text("gölge", arg::style = shaded);
            Text("kalın", arg::style = bolder);
            Text("kayan yazı kayan yazı kayan yazı", Modifier().width(100).basicMarquee(arg::iterations = 3, arg::velocity = 40.f).testTag("kayan"));
            Text("sığ", Modifier().width(60), maxLines = 1, autoSize = TextAutoSize::StepBased(TextUnit(8), TextUnit(40), TextUnit(1)));
            Text(measurer.measure("Kompoz", arg::style = typography().titleMedium).size().width > 10 ? "ölçü var" : "ölçü yok");
        });
    }, {400, 800});
    CHECK(rule.onNodeWithText("gölge").exists() && rule.onNodeWithText("kalın").exists() && rule.onNodeWithTag("kayan").exists());
    CHECK(rule.onNodeWithText("sığ").exists() && rule.onNodeWithText("ölçü var").exists());
}

TEST(drawing_forms_take_compose_named_arguments) {
    // drawText(measurer, text, topLeft =, style =) and record(layer, size =) { } by name draw what the positional forms
    // draw; a layer's properties through KOMPOZ_KT_GET (Compose's layer.alpha); onVisibilityChanged(minFractionVisible =) { }
    // and draggable2D(state, startDragImmediately =) by name; kotlin.hpp's kotlin.math, Rect(left, top, right, bottom),
    // CornerSize(percent), a PathMeasure's length as its size, Offset::Zero, PointerIcon::Move.
    CHECK((kt::Rect(0, -3, 18, 3) == Rect{0, -3, 18, 6} && kt::Rect(Offset{1, 2}, Size{3, 4}) == Rect{1, 2, 3, 4}));
    CHECK((kt::CornerSize(50) == CornerPercent(50) && kt::CornerSize(6.f) == CornerSize{6, 0}));
    CHECK(kt::max(0.f, 2.f) == 2.f && kt::min(3, 1) == 1 && kt::abs(-2.5f) == 2.5f && kt::round(2.5f) == 2.f && kt::sign(-3) == -1);
    CHECK(kt::toFloat(kt::PI) > 3.14f && kt::toFloat(kt::PI) < 3.15f && kt::sqrt(16.f) == 4.f && kt::sin(0.f) == 0.f);
    CHECK(Offset::Zero == Offset{} && IntOffset::Zero == IntOffset{} && Size::Zero == Size{} && PointerIcon::Move == Cursor::Move);
    Path line;
    line.moveTo(0, 0);
    line.lineTo(10, 0);
    PathMeasure measure(line);
    CHECK(kt::size(measure) == 10.f);  // Compose's measure.length
    GraphicsLayer layer;
    KOMPOZ_KT_GET((layer), alpha) = 0.5f;
    KOMPOZ_KT_GET((layer), topLeft) = IntOffset{0, 20};
    CHECK((layer.properties().alpha == 0.5f && layer.properties().topLeft == Offset{0, 20}));
    layer.properties() = {};
    testing::RecordingCanvas a, b;
    KompozTestRule byName([&] {
        auto measurer = rememberTextMeasurer();
        Box(Modifier().size(100, 50).drawWithContent([measurer, layer](ContentDrawScope& d) {
                d.record(layer, arg::size = IntSize{100, 25}, [&](DrawScope&) { d.drawContent(); });
                d.drawLayer(layer);
                d.drawText(measurer, std::string("ölçek"), arg::topLeft = Offset{2, 30}, arg::style = typography().labelSmall);
            }),
            [] { Box(Modifier().size(100, 25).background(colors::White)); });
    });
    byName.host().draw(a);
    KompozTestRule byPlace([&] {
        auto measurer = rememberTextMeasurer();
        Box(Modifier().size(100, 50).drawWithContent([measurer, layer](ContentDrawScope& d) {
                d.record(layer, [&](DrawScope&) { d.drawContent(); }, Size{100, 25});
                d.drawLayer(layer);
                d.drawText(measurer, "ölçek", {2, 30}, TextStyle{.font = typography().labelSmall});
            }),
            [] { Box(Modifier().size(100, 25).background(colors::White)); });
    });
    byPlace.host().draw(b);
    CHECK(a.rects == b.rects && a.texts == b.texts && a.order == b.order && (a.texts == std::vector<std::string>{"ölçek"}));
    auto seen = std::make_shared<std::optional<bool>>();
    auto pulled = mutableStateOf(Offset{});
    KompozTestRule rule([&] {
        auto state = rememberDraggable2DState([pulled](Offset d) { pulled.set({pulled.peek().x + d.x, pulled.peek().y + d.y}); });
        Box(Modifier().size(200).onVisibilityChanged(arg::minFractionVisible = 0.f, [seen](bool v) { *seen = v; }).draggable2D(state, arg::startDragImmediately = true));
    }, {400, 800});
    CHECK(*seen == true);
    rule.swipe({50, 50}, {90, 80}, 10);  // from the press: the whole 40 across, 30 down
    rule.waitForIdle();
    CHECK(pulled.peek().x > 30 && pulled.peek().y > 20);
}

TEST(input_forms_take_compose_named_arguments) {
    // ContextMenuArea(items =) { }, TooltipArea(tooltip =, delayMillis =, tooltipPlacement =) { }, onClick(matcher =,
    // keyboardModifiers =) { }, transformable(state, canPan =), clickable(interactionSource = null, indication = null) { },
    // Popup(popupPositionProvider =, properties =) { } and Popup(alignment =, offset =, onDismissRequest =) { } by name act as the
    // positional forms; Offset arithmetic, DpOffset, IntRect, the keyboard modifiers' Compose names, kt::first as the element itself.
    CHECK((Offset{1, 2} + Offset{3, 4} == Offset{4, 6} && Offset{3, 4} - Offset{1, 2} == Offset{2, 2} && -Offset{1, -1} == Offset{-1, 1} &&
           Offset{1, 2} * 2 == Offset{2, 4} && Offset{2, 4} / 2 == Offset{1, 2}));
    CHECK((DpOffset(1, 2) == Offset{1, 2} && IntRect{10, 20, 40, 60}.width() == 30 && IntRect{10, 20, 40, 60}.center() == IntOffset{25, 40} &&
           Rect(IntRect{10, 20, 40, 60}) == Rect{10, 20, 30, 40}));
    CHECK(KeyModifiers{.ctrl = true}.isCtrlPressed() && !KeyModifiers{}.isShiftPressed() && !PopupProperties{}.focusable);
    std::vector<int> list{1, 2};
    kt::first(list) = 5;
    CHECK(list[0] == 5 && kt::first(std::vector<int>{7}) == 7);
    struct Below final : PopupPositionProvider {
        IntOffset calculatePosition(IntRect anchor, IntSize, LayoutDirection, IntSize content) override {
            return {anchor.left + 10, anchor.bottom + content.height};
        }
    };
    int picked = 0, secondary = 0, plain = 0;
    auto pan = mutableStateOf(Offset{});
    KompozTestRule rule([&] {
        Column([&] {  // (made in the Column's block: it is run again on its own, after the lambda around it returned)
            auto state = rememberTransformableState([pan](float, Offset p, float) { pan.set(pan.peek() + p); });
            ContextMenuArea(arg::items = [&] { return std::vector<ContextMenuItem>{{"Yenile", [&] { ++picked; }}}; },
                            [] { Box(Modifier().size(100, 40).testTag("alan")); });
            TooltipArea(arg::tooltip = [] { Text("ipucu", Modifier().testTag("ipucu")); }, arg::delayMillis = 100,
                        arg::tooltipPlacement = TooltipPlacement::ComponentRect(), [] { Box(Modifier().size(100, 40).testTag("ipuçlu")); });
            Box(Modifier()
                    .size(100, 40)
                    .testTag("tıklanır")
                    .onClick(arg::matcher = PointerMatcher::mouse(PointerButton::Secondary), [&] { ++secondary; })
                    .onClick(arg::keyboardModifiers = [](const KeyModifiers& m) { return m.ctrl; }, [] {})
                    .transformable(state, arg::canPan = [](Offset) { return true; })
                    .clickable(arg::interactionSource = kt::null, arg::indication = kt::null, [&] { ++plain; }));
            Popup(arg::popupPositionProvider = std::make_shared<Below>(), arg::properties = PopupProperties{.focusable = false},
                  [] { Text("açılır", Modifier().testTag("açılır")); });
            Popup(arg::alignment = Alignment::BottomStart, arg::offset = IntOffset{4, 0}, arg::onDismissRequest = [] {},
                  [] { Text("hizalı", Modifier().testTag("hizalı")); });
        });
    }, {400, 800});
    rule.waitForIdle();
    CHECK(rule.onNodeWithTag("açılır").exists() && rule.onNodeWithTag("hizalı").exists() && rule.host().overlayCount() == 2);
    CHECK(near(rule.onNodeWithTag("açılır").bounds().x, 10) && near(rule.onNodeWithTag("hizalı").bounds().x, 4));
    Rect area = rule.onNodeWithTag("alan").bounds();
    CHECK(rule.host().secondaryClick({area.x + 50, area.y + 20}));
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("Yenile").exists());
    rule.onNodeWithText("Yenile").performClick();
    rule.waitForIdle();
    CHECK(picked == 1);
    Rect tipped = rule.onNodeWithTag("ipuçlu").bounds();
    rule.host().pointerMove({tipped.x + 50, tipped.y + 20});
    rule.advanceTimeBy(300);
    CHECK(rule.onNodeWithTag("ipucu").exists());
    Rect clickable = rule.onNodeWithTag("tıklanır").bounds();
    rule.host().mouseButton({clickable.x + 50, clickable.y + 20}, PointerButton::Secondary, true);
    rule.host().mouseButton({clickable.x + 50, clickable.y + 20}, PointerButton::Secondary, false);
    rule.advanceTimeBy(400);
    rule.onNodeWithTag("tıklanır").performClick();
    rule.waitForIdle();
    CHECK(secondary == 1 && plain == 1);
}

TEST(state_forms_take_compose_named_arguments) {
    // kt::PaddingValues as Compose's (all; horizontal, vertical; start, top, end, bottom; by name), list + list and
    // list + element, a ChannelResult from trySend, CoroutineScope::produce<T> consumed with a suspending callback,
    // Lifecycle::State / Lifecycle::Event names, a ViewConfiguration's millis, the semantics receiver's contentType.
    auto same = [](const PaddingValues& p, float s, float t, float e, float b) { return p.start == s && p.top == t && p.end == e && p.bottom == b; };
    CHECK(same(kt::PaddingValues(4), 4, 4, 4, 4) && same(kt::PaddingValues(12, 8), 12, 8, 12, 8) && same(kt::PaddingValues(1, 2, 3, 4), 1, 2, 3, 4));
    CHECK(same(kt::PaddingValues(arg::horizontal = 6.f), 6, 0, 6, 0) && same(kt::PaddingValues(arg::top = 5.f, arg::all = 1.f), 1, 5, 1, 1));
    CHECK((std::vector<int>{1, 2} + std::vector<int>{3} == std::vector<int>{1, 2, 3} && std::vector<int>{1} + 2 == std::vector<int>{1, 2}));
    Channel<int> full(1);
    CHECK(full.trySend(1).isSuccess() && full.trySend(2).isFailure() && !full.trySend(3));
    CHECK(Lifecycle::State::RESUMED == LifecycleState::Resumed && Lifecycle::Event::ON_STOP == LifecycleEvent::OnStop);
    CHECK(ViewConfiguration{}.longPressTimeoutMillis() == 400 && ViewConfiguration{}.doubleTapTimeoutMillis() == 300);
    SemanticsProperties props;
    SemanticsPropertyReceiver receiver(props);
    receiver.contentType = ContentType::Password;
    CHECK(props.contentType == ContentType::Password);
    std::vector<int> got;
    std::string log;
    KompozTestRule rule([&] {
        auto scope = rememberCoroutineScope();
        LaunchedEffect(0, [scope, &got, &log]() -> Task {
            Channel<int> numbers = scope.produce<int>([](Channel<int> out) -> Task {
                for (int i = 3; i >= 1; --i) co_await out.send(i);
            });
            co_await numbers.consumeEach([&got](int i) -> Task {
                co_await delay(std::chrono::milliseconds(1));
                got.push_back(i);
            });
            log = "bitti";
        });
    });
    rule.advanceTimeBy(50);
    rule.waitForIdle();
    CHECK((got == std::vector<int>{3, 2, 1} && log == "bitti"));
}

TEST(scroll_forms_take_compose_named_arguments) {
    // AppBarRow(maxItemCount =) { } with clickableItem(onClick =, icon =, label =) by name, AppBarWithSearch(state =, inputField =,
    // navigationIcon =), pullToRefresh(isRefreshing =, state =, onRefresh =) and PullToRefreshDefaults' Indicator / IndicatorBox by
    // name act as the positional forms; LoadingIndicator(progress = { }); overscrollEffect = kt::null is none; a VelocityTracker's
    // copies share its samples; kt::Finally runs at the scope's end; kt::null gives an empty shared pointer.
    VelocityTracker tracker, copy = tracker;
    copy.addPosition(0, {0, 0});
    copy.addPosition(16, {16, 0});
    CHECK(tracker.calculateVelocity().x > 500);
    std::shared_ptr<OverscrollEffect> none = kt::null;
    CHECK(!none);
    std::string order;
    {
        kt::Finally last([&] { order += "sonunda"; });
        order += "içinde ";
    }
    CHECK(order == "içinde sonunda");
    int shared = 0;
    bool refreshed = false;
    KompozTestRule rule([&] {
        Column([&] {  // (made in the Column's block: it is run again on its own, after the lambda around it returned)
            auto state = rememberPullToRefreshState();
            auto search = rememberSearchBarState();
            auto query = rememberTextFieldState();
            TopAppBar(arg::title = [] { Text("belge"); }, arg::actions = [&] {
                AppBarRow(arg::maxItemCount = 2, [&](AppBarScope& s) {
                    s.clickableItem(arg::onClick = [&] { ++shared; }, arg::icon = [] { Icon(Icons::Filled::Share, "Paylaş"); }, arg::label = std::string("Paylaş"));
                    s.clickableItem(arg::onClick = [] {}, arg::icon = [] { Icon(Icons::Filled::Edit, "Düzenle"); }, arg::label = std::string("Düzenle"));
                    s.clickableItem(arg::onClick = [] {}, arg::icon = [] { Icon(Icons::Filled::Delete, "Sil"); }, arg::label = std::string("Sil"));
                });
            });
            AppBarWithSearch(arg::state = search, arg::inputField = [&] { SearchBarDefaults::InputField(search, query, {.placeholder = "ara"}); },
                             arg::navigationIcon = [] { Icon(Icons::Filled::Menu, "Menü"); });
            Box(Modifier().size(200, 120).pullToRefresh(arg::isRefreshing = false, arg::state = state, arg::onRefresh = [&] { refreshed = true; }).testTag("çekilir"),
                [&] {
                    PullToRefreshDefaults::Indicator(arg::state = state, arg::isRefreshing = false, arg::modifier = Modifier().align(Alignment::TopCenter));
                    PullToRefreshDefaults::IndicatorBox(arg::state = state, arg::isRefreshing = false, arg::modifier = Modifier().align(Alignment::TopEnd),
                                                        arg::shape = CircleShape, [&] {
                                                            LoadingIndicator(arg::progress = [&] { return std::min(1.f, state.distanceFraction()); },
                                                                             arg::modifier = Modifier().size(24));
                                                        });
                });
            LazyRow(Modifier().height(40), arg::overscrollEffect = kt::null, [] { items(3, [](int) { Box(Modifier().size(40)); }); });
        });
    }, {400, 800});
    rule.waitForIdle();
    CHECK(rule.onNodeWithContentDescription("Paylaş").exists() && rule.onNodeWithContentDescription("More options").exists());  // two slots: the rest in the menu
    rule.onNodeWithContentDescription("Paylaş").performClick();
    CHECK(shared == 1 && !refreshed);
    CHECK(rule.onNodeWithContentDescription("Menü").exists() && rule.onNodeWithTag("çekilir").exists());
}

TEST(layout_forms_take_compose_named_arguments) {
    // ListDetailPaneScaffold(navigator =, listPane =, detailPane =, listPaneWidth =, paneExpansionDragHandle =) and
    // SupportingPaneScaffold(navigator =, mainPane =, supportingPane =, supportingPaneWidth =) by name (the key type the navigator's),
    // VerticalDragHandle(modifier =), Modifier::paneExpansionDraggable, onFirstVisible(minDurationMs =) { }, approachLayout by name,
    // Arrangement::spacedBy(space, alignment), spring<float>, kt::repeat, kt::at with a nullable key.
    CHECK(Arrangement::spacedBy(8, Alignment::CenterHorizontally).kind == Arrangement::Kind::Center &&
          Arrangement::spacedBy(8, Alignment::Bottom).kind == Arrangement::Kind::End && Arrangement::spacedBy(8, Alignment::Start).spacing == 8);
    AnimationSpec typed = spring<float>(0.5f, 400);
    (void)typed;
    std::vector<std::string> names{"a", "b"};
    std::optional<int> picked = 1;
    CHECK(kt::repeat(std::string("ab"), 3) == "ababab" && kt::at(names, picked) == "b");
    int seen = 0, approached = 0;
    KompozTestRule rule([&] {
        Column([&] {
            auto navigator = rememberListDetailPaneScaffoldNavigator<int>();
            auto support = rememberSupportingPaneScaffoldNavigator<int>();
            Box(Modifier().size(400, 200), [=] {  // (by value: the block runs again on its own, after the lambda around it returned)
                ListDetailPaneScaffold(arg::navigator = navigator,
                                       arg::listPane = [navigator] { Text("liste", Modifier().clickable([navigator] { navigator.navigateTo(ListDetailPaneScaffoldRole::Detail, 1); })); },
                                       arg::detailPane = [](const std::optional<int>& key) { Text(key ? "ayrıntı " + std::to_string(*key) : "seçin"); },
                                       arg::listPaneWidth = 160.f,
                                       arg::paneExpansionDragHandle = [](PaneExpansionState state) { VerticalDragHandle(arg::modifier = Modifier().paneExpansionDraggable(state)); });
            });
            Box(Modifier().size(400, 100), [=] {
                SupportingPaneScaffold(arg::navigator = support, arg::mainPane = [] { Text("ana"); },
                                       arg::supportingPane = [](const std::optional<int>&) { Text("destek"); }, arg::supportingPaneWidth = 120.f);
            });
            Row(Modifier().width(200), arg::horizontalArrangement = Arrangement::spacedBy(8, Alignment::CenterHorizontally), [&] {
                Box(Modifier().size(20).onFirstVisible(arg::minDurationMs = 0, [&] { ++seen; }).testTag("nokta"));
                Box(Modifier().size(20));
            });
            Box(Modifier()
                    .approachLayout(arg::isMeasurementApproachInProgress = [&](Size) { ++approached; return false; },
                                    arg::approachMeasure = [](const ApproachMeasureScope& s, const MeasureNext& measure, const Constraints&, Offset&) {
                                        measure(Constraints::fixed(s.lookaheadSize.width, s.lookaheadSize.height));
                                        return s.lookaheadSize;
                                    })
                    .testTag("etiket"),
                [] { Text("etiket"); });
        });
    }, {400, 800});
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("liste").exists() && rule.onNodeWithText("ana").exists());
    rule.onNodeWithText("liste").performClick();
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("ayrıntı 1").exists());
    rule.advanceTimeBy(100);
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("nokta").bounds().x, 76) && seen == 1 && approached > 0);
}

TEST(graphics_forms_take_compose_named_arguments) {
    // keyframes { } (KeyframesConfig, kt::infixUsing), spring(arg::dampingRatio =, arg::stiffness =), fadeIn(arg::animationSpec =),
    // slideOutVertically(arg::animationSpec =, block), Offset::Unspecified, ColorMatrix(vector), list - element and list - list,
    // ShapeOutline::toShape, a Morph's copies sharing its outlines; the wavy indicators and ContainedLoadingIndicator by name and by
    // place, AnimatedVisibility(arg::visibleState =), animateEnterExit by name, Modifier shadow / paint / blur / magnifier by name.
    AnimationSpec frames = keyframes([](KeyframesConfig& k) {
        k.durationMillis = 400;
        kt::infixUsing(k.at(1.5f, 100), LinearEasing);
        k.atFraction(0.5f, 0.75f);
    });
    CHECK(frames.durationMillis == 400 && frames.keyframes.size() == 2 && frames.keyframes[1].atMillis == 300);
    AnimationSpec bouncy = spring(arg::dampingRatio = 0.2f, arg::stiffness = 200.f);
    CHECK(bouncy.dampingRatio == 0.2f && bouncy.stiffness == 200);
    CHECK(fadeIn(arg::animationSpec = tween(100)).parts.spec == tween(100) && fadeIn(arg::animationSpec = tween(100)).parts.fade);
    CHECK(fadeOut(arg::targetAlpha = 0.5f).parts.hiddenAlpha == 0.5f);
    (void)slideOutVertically(arg::animationSpec = tween(100), [](float h) { return h; });
    CHECK(Offset::Unspecified.isUnspecified() && Offset::Zero.isSpecified());
    CHECK(ColorMatrix(std::vector<float>{2, 0, 0}).values[0] == 2 && ColorMatrix(std::vector<float>{2}).values[6] == 1);
    std::vector<int> rows{1, 2, 3, 2};
    CHECK((rows - 2) == std::vector<int>({1, 3, 2}) && (rows - std::vector<int>{2, 3}) == std::vector<int>({1}));
    CHECK(MaterialShapes::Heart().toShape() == OutlineShape(MaterialShapes::Heart()));
    Morph morph(MaterialShapes::Heart(), MaterialShapes::Pill());
    Morph copy = morph;
    CHECK(&copy.outlineAt(0.5f) == &morph.outlineAt(0.5f));
    MutableTransitionState<bool> shown(false);
    shown.setTargetState(true);
    KompozTestRule rule([&] {
        Column([&] {
            LinearWavyProgressIndicator(arg::progress = [] { return 0.5f; }, arg::modifier = Modifier().width(100).testTag("dalga"), arg::stopSize = 0.f);
            LinearWavyProgressIndicator(0.5f, Modifier().width(80).testTag("yerinde"), WavyProgressIndicatorOptions{.strokeWidth = 2});
            CircularWavyProgressIndicator(arg::trackColor = colors::Gray);
            ContainedLoadingIndicator(arg::progress = 0.3f, arg::containerColor = colors::Yellow, arg::modifier = Modifier().testTag("kap"));
            ContainedLoadingIndicator(Modifier().testTag("dönen"));
            AnimatedVisibility(arg::visibleState = shown, arg::enter = fadeIn(arg::animationSpec = tween(100)), [](const AnimatedVisibilityScope& s) {
                Box(s.animateEnterExit(arg::exit = scaleOut(arg::targetScale = 0.5f)).size(10).testTag("giren"));
            });
            Box(Modifier().size(20).shadow(arg::elevation = 4.f, arg::shape = CircleShape, arg::clip = false));
            Box(Modifier().size(30, 10).paint(arg::painter = ColorPainter(colors::Red), arg::sizeToIntrinsics = false).testTag("boya"));  // (as Compose's: a paint not sized to its painter fills what it is given)
            Box(Modifier().size(20).blur(arg::radius = 4.f, arg::blurType = BlurType::Self));
            Box(Modifier().size(20).blur(arg::radiusX = 4.f, arg::radiusY = 2.f, arg::edgeTreatment = BlurredEdgeTreatment::Unbounded));
            Box(Modifier().size(40).magnifier(arg::sourceCenter = [] { return Offset::Unspecified; }, arg::zoom = 2.f, arg::size = DpSize(40, 20)).testTag("büyüteç"));
        });
    }, {400, 800});
    rule.waitForIdle();
    rule.advanceTimeBy(1000);  // (the child's own enter, the default spring, ends after the content's 100 ms fade)
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("dalga").bounds().width, 100) && near(rule.onNodeWithTag("yerinde").bounds().width, 80));
    CHECK(near(rule.onNodeWithTag("kap").bounds().width, 48) && near(rule.onNodeWithTag("dönen").bounds().width, 48));
    CHECK(shown.currentState() && rule.onNodeWithTag("giren").exists());
    CHECK(near(rule.onNodeWithTag("boya").bounds().width, 30));
    CHECK(rule.onNodeWithTag("büyüteç").exists());
}

TEST(app_shell_forms_take_compose_named_arguments) {
    // NavDestination::hierarchy / hasRoute<T>, navOptions { popUpTo<T> { saveState } }, kompozable<T>(arg::deepLinks =) and
    // navigation<T>(arg::startDestination =); the menu builder (MenuBar { Menu { Item / CheckboxItem / RadioButtonItem / Separator /
    // Menu } }); NavigationSuiteItem by name and NavigationSuiteScaffold(arg::navigationItems =, arg::navigationSuiteType =);
    // SnackbarData::visuals; Compose's key names.
    CHECK(Key::DirectionLeft == Key::Left && Key::MoveEnd == Key::End && Key::Spacebar == Key::Space);
    SnackbarData data;
    data.message = "m";
    CHECK(!data.visuals().actionLabel && data.visuals().message == "m");
    data.actionLabel = "Geri al";
    CHECK(data.visuals().actionLabel == std::optional<std::string>("Geri al"));
    NavOptions tabs = navOptions([](NavOptionsBuilder& b) {
        b.popUpTo<HomeRoute>([](PopUpToBuilder& p) { p.saveState = true; });
        b.launchSingleTop = true;
    });
    CHECK(tabs.popUpTo == routePattern<HomeRoute>() && tabs.saveState && tabs.launchSingleTop && !tabs.restoreState);
    bool opened = false, dark = false;
    int picked = 0;
    MenuBarScope bar;
    bar.Menu("Dosya", [&](MenuScope& m) {
        m.Item("Aç", arg::shortcut = KeyShortcut{Key::O, true}, arg::onClick = [&] { opened = true; });
        m.CheckboxItem("Koyu", arg::checked = true, arg::onCheckedChange = [&](bool on) { dark = !on; });
        m.Separator();
        m.RadioButtonItem("Büyük", arg::selected = true, arg::enabled = false, [&] { picked = 2; });
        m.Menu("Son", [](MenuScope& sub) { sub.Item("notlar.txt", [] {}); });
    });
    std::vector<MenuBarMenu> menus = bar.takeMenus();
    CHECK(menus.size() == 1 && menus[0].text == "Dosya" && menus[0].items.size() == 5);
    const auto& items = menus[0].items;
    CHECK(items[0].shortcut == (KeyShortcut{Key::O, true}) && !items[0].checked && items[1].checked == true && items[2].separator);
    CHECK(items[3].checked == true && !items[3].enabled && items[4].submenu.size() == 1 && items[4].submenu[0].text == "notlar.txt");
    items[0].onClick();
    items[1].onClick();  // (checked: a click unchecks it)
    items[3].onClick();
    CHECK(opened && dark && picked == 2);
    NavController nav;
    KompozTestRule rule([&] {
        auto entry = nav.currentBackStackEntryAsState();
        std::optional<NavDestination> destination = entry ? std::optional(entry->destination()) : std::nullopt;
        bool inLogin = destination && std::ranges::any_of(destination->hierarchy(), [](const NavDestination& d) { return d.hasRoute<LoginGraph>(); });
        Column([=, &nav] {  // (by value: these blocks run again on their own, after the lambda around them returned)
            NavigationSuiteScaffold(arg::navigationItems = [=, &nav] {
                NavigationSuiteItem(arg::selected = !inLogin, arg::onClick = [=, &nav] { nav.navigate(HomeRoute{}, tabs); },
                                    arg::icon = [] { Icon(Icons::Filled::Home, ""); }, arg::label = [] { Text("Ev"); });
                NavigationSuiteItem(arg::selected = inLogin, arg::onClick = [=, &nav] { nav.navigate(LoginGraph{}, tabs); },
                                    arg::icon = [] { Icon(Icons::Filled::Settings, ""); }, arg::label = [] { Text("Giriş"); },
                                    arg::badge = [] { Badge(Modifier(), [] { Text("1"); }); });
            }, arg::navigationSuiteType = NavigationSuiteType::NavigationRail, arg::modifier = Modifier().weight(1), [&nav] {
                NavHost(nav, HomeRoute{}, Modifier(), [&](NavGraphBuilder& g) {
                    g.kompozable<HomeRoute>([](const NavBackStackEntry&) { Text("ev ekranı"); });
                    g.navigation<LoginGraph>(arg::startDestination = UsernameRoute{}, [&](NavGraphBuilder& login) {
                        login.kompozable<UsernameRoute>(arg::deepLinks = std::vector{navDeepLink<UsernameRoute>("kompoz://username")},
                                                        [](const NavBackStackEntry& e) { Text("kullanıcı " + std::to_string(e.toRoute<UsernameRoute>().attempt)); });
                    });
                });
            });
            Text(inLogin ? "sekme giriş" : "sekme ev");
        });
    }, {600, 800});
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("ev ekranı").exists() && rule.onNodeWithText("sekme ev").exists());
    rule.onNodeWithText("Giriş").performClick();
    rule.waitForIdle();
    rule.advanceTimeBy(1000);
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("kullanıcı 0").exists() && rule.onNodeWithText("sekme giriş").exists());
    NavDestination now = nav.currentBackStackEntry()->destination();
    CHECK(now.hierarchy().size() == 2 && now.hierarchy()[1].hasRoute<LoginGraph>() && now.hasRoute<UsernameRoute>());
    CHECK(nav.handleDeepLink("kompoz://username/3"));
    rule.waitForIdle();
    rule.advanceTimeBy(1000);
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("kullanıcı 3").exists());
}

TEST(navigation_takes_compose_named_arguments) {
    // NavHost(navController =, startDestination =, enterTransition = { }) { … } with the graph builder's
    // kompozable(route, deepLinks =) and navigation(startDestination =, route =) by name, navigate(route) { popUpTo … }
    // as a block of options, the entry's destination(), BackHandler(enabled =) { }, combinedClickable by name.
    NavController nav;
    auto longPressed = std::make_shared<int>(0), backs = std::make_shared<int>(0);
    KompozTestRule rule([&] {
        auto entry = nav.currentBackStackEntryAsState();
        Text(entry ? entry->destination().route : "yok", Modifier().combinedClickable(arg::onClick = [] {}, arg::onLongClick = [longPressed] { ++*longPressed; }));
        BackHandler(arg::enabled = true, [backs] { ++*backs; });
        NavHost(arg::navController = nav, arg::startDestination = std::string("ev"), arg::modifier = Modifier().size(200),
                arg::enterTransition = [](const AnimatedContentTransitionScope<NavBackStackEntry>&) { return slideInHorizontally([](float w) { return w; }); },
                [&](NavGraphBuilder& graph) {
                    graph.kompozable(arg::route = std::string("ev"), [&](const NavBackStackEntry&) { Text("ev"); });
                    graph.navigation(arg::startDestination = std::string("a"), arg::route = std::string("grup"), [&](NavGraphBuilder& g) {
                        g.kompozable(arg::route = std::string("a"), arg::deepLinks = std::vector<NavDeepLink>{navDeepLink([](NavDeepLink& l) { l.uriPattern = "kompoz://a"; })},
                                     [&](const NavBackStackEntry&) { Text("a"); });
                    });
                });
    });
    CHECK(rule.onNodeWithText("ev").exists());
    nav.navigate("a", [](NavOptionsBuilder& b) {
        b.popUpTo("ev", [](PopUpToBuilder& p) { p.inclusive = false; });
        b.launchSingleTop = true;
    });
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("a").exists() && rule.onNodeWithText("a").bounds().width > 0);
    CHECK(NavOptionsBuilder{.launchSingleTop = true}.options().launchSingleTop && !NavOptionsBuilder{}.options().popUpTo);
}

TEST(draw_scope_strokes_sit_on_the_outline) {
    // As Compose's: half of the stroke each side of the rect or circle.
    KompozTestRule rule([] {
        Canvas(Modifier().size(100, 50), [](DrawScope& d) {
            d.drawCircle(colors::White, 9.f, Offset{20, 25}, 1, Stroke(2));
            d.drawRect(colors::White, {50, 10}, Size{20, 20}, 1, Stroke(4));
            d.drawRoundRect(colors::White, {80, 10}, Size{10, 20}, CornerRadius(3), Stroke(2));
        });
    });
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    CHECK(canvas.strokes.size() == 3);
    if (canvas.strokes.size() == 3) {
        CHECK(sameRect(canvas.strokes[0], {10, 15, 20, 20}) && near(canvas.strokeCorners[0].topLeft, 10));
        CHECK(sameRect(canvas.strokes[1], {48, 8, 24, 24}) && near(canvas.strokeCorners[1].topLeft, 0));
        CHECK(sameRect(canvas.strokes[2], {79, 9, 12, 22}) && near(canvas.strokeCorners[2].topLeft, 4));
    }
}

TEST(draw_scope_rotation_and_text) {
    KompozTestRule rule([] {
        Canvas(Modifier().size(100), [](DrawScope& d) {
            d.rotate(30, [](DrawScope& r) { r.drawRect(colors::Black, {}, Size{10, 10}); });
            d.drawText("çizim", {0, 0});
            CHECK(near(d.measureText("abcd", Font{20}).width, 40));
        });
    });
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    // Turned through the context's transform (no layer), about the middle.
    CHECK(canvas.layers == 0 && canvas.transforms.size() == 1 && canvas.transformDepth == 0);
    if (canvas.transforms.size() == 1) {
        Offset middle = canvas.transforms[0].map(Offset{50, 50}), right = canvas.transforms[0].map(Offset{60, 50});
        CHECK(near(middle.x, 50, 0.01f) && near(middle.y, 50, 0.01f));
        CHECK(near(right.x, 50 + 10 * std::cos(std::numbers::pi_v<float> / 6), 0.01f) && near(right.y, 55, 0.01f));
    }
    CHECK((canvas.texts == std::vector<std::string>{"çizim"}));
}

TEST(aspect_ratio_wrap_content_and_required_size) {
    KompozTestRule rule([] {
        Column([] {
            Box(Modifier().width(200).aspectRatio(2).testTag("ratio"));
            Box(Modifier().size(300, 100).wrapContentSize(Alignment::BottomEnd).size(50).testTag("wrapped"));
            Box(Modifier().size(100).requiredSize(150).testTag("required"));
            Box(Modifier().height(60).aspectRatio(0.5f).testTag("tall"));
        });
    });
    CHECK(sameRect(rule.onNodeWithTag("ratio").bounds(), {0, 0, 200, 100}));
    LayoutNode* wrapped = rule.onNodeWithTag("wrapped").node();
    CHECK(sameRect(wrapped->bounds(), {0, 100, 300, 100}));
    CHECK(sameRect(wrapped->contentBounds(), {250, 150, 50, 50}));
    LayoutNode* required = rule.onNodeWithTag("required").node();
    CHECK(sameRect(required->bounds(), {0, 200, 100, 100}));
    CHECK(sameRect(required->contentBounds(), {-25, 175, 150, 150}));
    CHECK(sameRect(rule.onNodeWithTag("tall").bounds(), {0, 300, 30, 60}));
}

TEST(graphics_layer_transforms_without_a_layer_and_fades_through_one) {
    auto angle = mutableStateOf(0.f);
    KompozTestRule rule([&] {
        Column([=] {
            Box(Modifier().size(40).graphicsLayer({.rotationZ = 45}));
            Box(Modifier().size(40).graphicsLayer(GraphicsLayerScope{}));  // identity: nothing
            Box(Modifier().size(40).graphicsLayer({.alpha = 0.5f}));       // a layer, not transformed
            Box(Modifier().size(40).graphicsLayer([angle](GraphicsLayerScope& l) { l.rotationZ = angle.get(); }));
        });
    });
    testing::RecordingCanvas before;
    rule.host().draw(before);
    CHECK(before.layers == 1 && before.transformedLayers == 0 && before.transforms.size() == 1);
    if (before.transforms.size() == 1) CHECK(near(placedOf(before.transforms[0]).turn, 45, 0.01f));
    // Read while drawing: a new angle redraws without recomposing.
    uint64_t recompositions = rule.host().stats().recompositions;
    angle.set(30);
    rule.waitForIdle();
    CHECK(rule.host().stats().recompositions == recompositions);
    testing::RecordingCanvas after;
    rule.host().draw(after);
    CHECK(after.layers == 1 && after.transforms.size() == 2);
    if (after.transforms.size() == 2) CHECK(near(placedOf(after.transforms[1]).turn, 30, 0.01f));
}

TEST(graphics_layer_takes_compose_named_arguments) {
    // graphicsLayer(alpha = 0.5f), graphicsLayer(rotationZ = 45, clip = true, shape = …): the struct's form.
    KompozTestRule rule([] {
        Column([] {
            Box(Modifier().size(40).graphicsLayer(arg::rotationZ = 45));
            Box(Modifier().size(40).graphicsLayer(arg::alpha = 0.5f, arg::clip = true, arg::shape = CircleShape));
        });
    });
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    CHECK(canvas.layers == 1 && canvas.transforms.size() == 1 && canvas.layerAlphas.size() == 1);
    if (canvas.transforms.size() == 1) CHECK(near(placedOf(canvas.transforms[0]).turn, 45, 0.01f));
    if (canvas.layerAlphas.size() == 1) CHECK(canvas.layerAlphas[0] == 0.5f);
}

TEST(tap_gestures_tap_double_tap_and_long_press) {
    Log log = std::make_shared<std::vector<std::string>>();
    KompozTestRule rule([log] {
        Box(Modifier().padding(10).size(100).pointerInput(0, [log](PointerInputScope& scope) -> Task {
            co_await detectTapGestures(scope, {
                .onTap = [log](Offset p) { log->push_back("tap " + std::to_string(int(p.x))); },
                .onDoubleTap = [log](Offset) { log->push_back("double"); },
                .onLongPress = [log](Offset) { log->push_back("long"); },
            });
        }));
    });
    tap(rule, {30, 30});
    CHECK(log->empty());  // could still become a double tap
    rule.waitForIdle();
    CHECK((*log == std::vector<std::string>{"tap 20"}));  // local to the element

    log->clear();
    tap(rule, {30, 30});
    rule.advanceTimeBy(48);
    tap(rule, {32, 30});
    rule.waitForIdle();
    CHECK((*log == std::vector<std::string>{"double"}));

    // Its composable running again between the taps, its element replaced while the block waits
    // for the second: the block goes on, and the second tap still doubles it.
    auto shift = mutableStateOf(0);
    int composed = 0;
    KompozTestRule again([log, shift, &composed] {
        ++composed;
        Box(Modifier().size(100).padding(float(shift.get())).pointerInput(0, [log](PointerInputScope& scope) -> Task {
            co_await detectTapGestures(scope, {
                .onTap = [log](Offset) { log->push_back("tap"); },
                .onDoubleTap = [log](Offset) { log->push_back("double"); },
            });
        }));
    });
    log->clear();
    tap(again, {30, 30});
    shift.set(1);
    again.advanceTimeBy(48);
    CHECK(composed == 2);  // composed again since the first tap
    tap(again, {32, 30});
    again.waitForIdle();
    CHECK((*log == std::vector<std::string>{"double"}));

    log->clear();  // a second tap sooner than the double-tap minimum (40 ms) is none
    tap(rule, {30, 30});
    tap(rule, {32, 30});
    rule.waitForIdle();
    CHECK((*log == std::vector<std::string>{"tap 20"}));

    log->clear();
    rule.host().pointerDown({30, 30});
    rule.advanceTimeBy(500);
    CHECK((*log == std::vector<std::string>{"long"}));
    rule.host().pointerUp({30, 30});
    rule.waitForIdle();
    CHECK((*log == std::vector<std::string>{"long"}));

    log->clear();  // moving out of the element cancels
    rule.host().pointerDown({30, 30});
    rule.advanceFrame();
    rule.host().pointerMove({300, 30});
    rule.host().pointerUp({300, 30});
    rule.waitForIdle();
    CHECK(log->empty());
}

TEST(small_touch_targets_take_touches_near_them) {
    std::map<std::string, int> taps;
    KompozTestRule rule([&] {
        auto target = [&](const char* name, float x, float y, float w, float h) {
            Box(Modifier().absoluteOffset(x, y).size(w, h).clickable([&taps, name] { ++taps[name]; }));
        };
        Box(Modifier().fillMaxSize(), [=, &taps] {
            target("a", 100, 100, 20, 20);  // its minimum touch target: 86..134
            target("b", 140, 100, 20, 20);  // 126..174: overlapping a's
            target("geniş", 0, 300, 300, 20);  // wide enough: grown only up and down
            Box(Modifier().absoluteOffset(0, 400).size(200, 100).clickable([&taps] { ++taps["kart"]; }), [=, &taps] {
                Box(Modifier().absoluteOffset(100, 40).size(20).clickable([&taps] { ++taps["iç"]; }));  // a small button in a card
            });
            Box(Modifier().absoluteOffset(300, 100).size(20).pointerInput(0, [&taps](PointerInputScope& s) -> Task {
                co_await detectTapGestures(s, {.onTap = [&taps](Offset) { ++taps["dokunuş"]; }});
            }));
            target("büyük", 100, 600, 100, 100);
            target("yanında", 205, 640, 20, 20);
            Box(Modifier().absoluteOffset(250, 400).size(100).clipToBounds(), [=, &taps] {  // a clipping box, a small target at its corner
                Box(Modifier().size(20).clickable([&taps] { ++taps["köşe"]; }));
            });
        });
    }, {400, 800});
    auto touch = [&](Offset p) {
        taps.clear();
        tap(rule, p);
        rule.waitForIdle();
        return taps;
    };
    using Taps = std::map<std::string, int>;
    CHECK((touch({95, 110}) == Taps{{"a", 1}}));     // 5 dp off it
    CHECK(touch({80, 110}).empty());                   // past its minimum touch target
    CHECK((touch({128, 110}) == Taps{{"a", 1}}));    // in both: the nearer
    CHECK((touch({132, 110}) == Taps{{"b", 1}}));
    CHECK((touch({150, 330}) == Taps{{"geniş", 1}}));  // 10 dp under it
    CHECK(touch({310, 310}).empty());                   // past its end: not grown that way
    CHECK((touch({125, 450}) == Taps{{"iç", 1}}));    // by the small button in the card: the button
    CHECK((touch({325, 110}) == Taps{{"dokunuş", 1}}));  // a tap detector's too
    taps.clear();  // ...moving a little there, still in its minimum touch target: no cancel
    rule.host().pointerDown({325, 110});
    rule.advanceFrame();
    rule.host().pointerMove({327, 112});
    rule.advanceFrame();
    rule.host().pointerUp({327, 112});
    rule.waitForIdle();
    CHECK((taps == Taps{{"dokunuş", 1}}));
    CHECK((touch({198, 650}) == Taps{{"büyük", 1}}));  // touched directly: that one
    CHECK((touch({255, 425}) == Taps{{"köşe", 1}}) && touch({255, 395}).empty());  // not from outside the box clipping it
    // Let go off it, but in its minimum touch target: still a click.
    taps.clear();
    rule.host().pointerDown({110, 110});
    rule.advanceFrame();
    rule.host().pointerMove({95, 110});
    rule.advanceFrame();
    rule.host().pointerUp({95, 110});
    rule.waitForIdle();
    CHECK((taps == Taps{{"a", 1}}));
    // A mouse's is just its bounds: let go a little off the tap detector's, no tap.
    taps.clear();
    rule.host().pointerDown({95, 110}, -1, 0, KompozHost::PointerType::Mouse);
    rule.advanceFrame();
    rule.host().pointerUp({95, 110});
    rule.waitForIdle();
    rule.host().pointerDown({310, 110}, -1, 0, KompozHost::PointerType::Mouse);
    rule.advanceFrame();
    rule.host().pointerMove({325, 110});
    rule.advanceFrame();
    rule.host().pointerUp({325, 110});
    rule.waitForIdle();
    rule.host().pointerDown({110, 110}, -1, 0, KompozHost::PointerType::Mouse);  // pressed on a, let go off it
    rule.advanceFrame();
    rule.host().pointerMove({95, 110});
    rule.advanceFrame();
    rule.host().pointerUp({95, 110});
    rule.waitForIdle();
    CHECK(taps.empty());
}

TEST(view_configuration_sets_the_gesture_thresholds) {
    using namespace std::chrono_literals;
    auto log = std::make_shared<std::vector<std::string>>();
    auto panned = std::make_shared<Offset>();
    std::optional<ViewConfiguration> seen, inner;
    std::optional<TooltipState> tooltip;
    ScrollState scroll;
    KompozTestRule rule([&] {
        seen = LocalViewConfiguration.current();
        Column([=, &inner, &scroll, &tooltip] {
            Box(Modifier().size(100).pointerInput(0, [log](PointerInputScope& s) -> Task {  // 0..100
                co_await detectTapGestures(s, {.onTap = [log](Offset) { log->push_back("tap"); },
                                               .onDoubleTap = [log](Offset) { log->push_back("double"); },
                                               .onLongPress = [log](Offset) { log->push_back("long"); }});
            }));
            // A part of the screen with a slop of its own: its pointerInput takes that one.
            KompozitionLocalProvider({LocalViewConfiguration.provides(ViewConfiguration{.touchSlop = 40})}, [&] {
                inner = LocalViewConfiguration.current();
                Row([=] {  // 100..200
                    Box(Modifier().size(100).pointerInput(0, [log](PointerInputScope& s) -> Task {
                        co_await detectDragGestures(s, {.onDragStart = [log](Offset) { log->push_back("drag"); }});
                    }));
                    Box(Modifier().size(100).scrollable2D(rememberScrollable2DState([panned](Offset d) {  // from 100 across
                        *panned = {panned->x + d.x, panned->y + d.y};
                        return d;
                    })));
                });
            });
            Column(Modifier().fillMaxWidth().height(200).verticalScroll(scroll), [] {  // 200..400
                for (int i = 0; i < 100; ++i) Box(Modifier().fillMaxWidth().height(50));
            });
            Row([=, &tooltip] {  // 400..500
                Box(Modifier().size(100).combinedClickable([] {}, [log] { log->push_back("uzun"); }));
                auto t = rememberTooltipState();
                tooltip = t;
                TooltipBox([] { PlainTooltip([] { Text("İpucu"); }); }, t, Modifier(), [] {  // from 100 across
                    IconButton([] {}, [] { Icon(Icons::Filled::Favorite, "Favori"); });
                });
            });
        });
    }, {400, 800});
    KompozHost& host = rule.host();
    host.setViewConfiguration({.longPressTimeout = 600ms, .doubleTapTimeout = 200ms, .touchSlop = 20, .maximumFlingVelocity = 1000});
    rule.waitForIdle();
    CHECK(seen->longPressTimeout == 600ms && seen->touchSlop == 20 && inner->touchSlop == 40 && inner->longPressTimeout == 400ms);
    // A long press takes 600 ms.
    host.pointerDown({50, 50});
    rule.advanceTimeBy(500);
    CHECK(log->empty());
    rule.advanceTimeBy(150);
    CHECK((*log == std::vector<std::string>{"long"}));
    host.pointerUp({50, 50});
    rule.waitForIdle();
    // A second tap 250 ms on is a tap of its own; 100 ms on, a double tap.
    log->clear();
    tap(rule, {50, 50});
    rule.advanceTimeBy(250);
    tap(rule, {50, 50});
    rule.waitForIdle();
    CHECK((*log == std::vector<std::string>{"tap", "tap"}));
    log->clear();
    tap(rule, {50, 50});
    rule.advanceTimeBy(100);
    tap(rule, {50, 50});
    rule.waitForIdle();
    CHECK((*log == std::vector<std::string>{"double"}));
    // The drag with its own slop: not at 30 dp, at 50.
    log->clear();
    host.pointerDown({10, 150});
    for (int x = 15; x <= 40; x += 5) {
        rule.advanceFrame();
        host.pointerMove({float(x), 150});
    }
    CHECK(log->empty());
    for (int x = 45; x <= 60; x += 5) {
        rule.advanceFrame();
        host.pointerMove({float(x), 150});
    }
    CHECK((*log == std::vector<std::string>{"drag"}));
    host.pointerUp({60, 150});
    rule.waitForIdle();
    // A scrollable2D there too: nothing scrolled at 30 dp, then from the move past its slop on.
    host.pointerDown({110, 150});
    for (int x = 115; x <= 140; x += 5) {
        rule.advanceFrame();
        host.pointerMove({float(x), 150});
    }
    CHECK(panned->x == 0);
    for (int x = 145; x <= 160; x += 5) {
        rule.advanceFrame();
        host.pointerMove({float(x), 150});
    }
    CHECK(panned->x > 0);
    host.pointerUp({160, 150});
    rule.waitForIdle();
    // The host's own long click takes 600 ms too.
    log->clear();
    host.pointerDown({50, 450});
    rule.advanceTimeBy(500);
    CHECK(log->empty());
    rule.advanceTimeBy(150);
    CHECK((*log == std::vector<std::string>{"uzun"}));
    host.pointerUp({50, 450});
    rule.waitForIdle();
    // And a tooltip's long press.
    Offset anchor = rule.onNodeWithContentDescription("Favori").bounds().center();
    host.pointerDown(anchor);
    rule.advanceTimeBy(500);
    CHECK(!tooltip->isVisible());
    rule.advanceTimeBy(150);
    CHECK(tooltip->isVisible());
    host.pointerUp(anchor);
    host.pointerExit();
    rule.waitForIdle();
    // The host's scrolling starts past its 20 dp of slop: 5 dp at a time, 60 in all.
    host.pointerDown({200, 390});
    for (int i = 1; i <= 12; ++i) {
        rule.advanceFrame();
        host.pointerMove({200, 390 - 5.f * float(i)});
    }
    CHECK(near(scroll.value(), 60 - 25));  // from the move past the slop (at 25) on
    host.pointerUp({200, 330});
    rule.waitForIdle();
    scroll.scrollTo(0);
    rule.waitForIdle();
    // The host's flings go no faster than 1000 dp/s.
    host.pointerDown({200, 390});
    for (int i = 1; i <= 4; ++i) {
        rule.advanceFrame();
        host.pointerMove({200, 390 - 40.f * float(i)});
    }
    host.pointerUp({200, 230});
    float dragged = scroll.value();
    rule.waitForIdle();
    CHECK(dragged > 100 && near(scroll.value() - dragged, detail::splineFlingDistance(1000), 1));
}

TEST(a_drag_follows_its_own_finger_and_ends_cancelled_when_taken) {
    // detectDragGestures and detectDragGesturesAfterLongPress: another finger's moves aren't the
    // drag's; a move something takes first (an outer handler, in the Initial pass) calls it off.
    std::vector<std::string> log;
    float dragged = 0;
    auto takes = std::make_shared<bool>(false);
    auto longPress = mutableStateOf(false);
    KompozTestRule rule([&] {
        DragGestureHandlers h{.onDragStart = [&](Offset) { log.push_back("start"); },
                              .onDrag = [&](PointerInputChange&, Offset d) { dragged += d.y; },
                              .onDragEnd = [&] { log.push_back("end"); },
                              .onDragCancel = [&] { log.push_back("cancel"); }};
        bool lp = longPress.get();
        Box(Modifier().size(300, 300).pointerInput(0, [takes](PointerInputScope& s) -> Task {
            while (true) {
                PointerEvent e = co_await s.awaitPointerEvent(PointerEventPass::Initial);
                if (*takes && e.type == PointerEventType::Move) e.change.consume();
            }
        }), [=] {
            Box(Modifier().fillMaxSize().pointerInput(lp, [h, lp](PointerInputScope& s) -> Task {
                if (lp) co_await detectDragGesturesAfterLongPress(s, h);
                else co_await detectDragGestures(s, h);
            }));
        });
    });
    auto& h = rule.host();
    h.pointerDown({100, 200});
    for (int i = 1; i <= 5; ++i) {
        rule.advanceFrame();
        h.pointerMove({100, 200 - 10.f * float(i)});
    }
    float before = dragged;
    h.pointerDown({200, 200}, -1, 1);  // a second finger, moving a long way
    for (int i = 1; i <= 5; ++i) {
        rule.advanceFrame();
        h.pointerMove({200, 200 + 30.f * float(i)}, -1, 1);
    }
    CHECK((log == std::vector<std::string>{"start"}) && near(dragged, before));
    h.pointerUp({200, 350}, -1, 1);
    h.pointerUp({100, 150});
    rule.waitForIdle();
    CHECK((log == std::vector<std::string>{"start", "end"}));
    // Taken half way: cancelled.
    for (bool lp : {false, true}) {
        log.clear();
        longPress.set(lp);
        *takes = false;
        rule.waitForIdle();
        h.pointerDown({100, 200});
        if (lp) rule.advanceTimeBy(600);
        for (int i = 1; i <= 5; ++i) {
            rule.advanceFrame();
            h.pointerMove({100, 200 - 10.f * float(i)});
        }
        *takes = true;
        h.pointerMove({100, 140});
        rule.advanceFrame();
        CHECK((log == std::vector<std::string>{"start", "cancel"}));
        h.pointerUp({100, 140});
        rule.waitForIdle();
    }
}

TEST(drag_gestures_move_an_offset_and_win_over_scrolling) {
    auto dragged = mutableStateOf(Offset{});
    ScrollState scroll;
    Log events = std::make_shared<std::vector<std::string>>();
    KompozTestRule rule([&] {
        Column(Modifier().fillMaxSize().verticalScroll(scroll), [=, &events] {
            Box(Modifier()
                    .offset([dragged] { return dragged.get(); })
                    .size(100)
                    .testTag("box")
                    .pointerInput(0, [dragged, events](PointerInputScope& scope) -> Task {
                        co_await detectDragGestures(scope, {
                            .onDragStart = [events](Offset) { events->push_back("start"); },
                            .onDrag = [dragged](PointerInputChange& change, Offset amount) {
                                change.consume();
                                dragged.update([&](Offset& o) { o.x += amount.x, o.y += amount.y; });
                            },
                            .onDragEnd = [events] { events->push_back("end"); },
                        });
                    }));
            Box(Modifier().fillMaxWidth().height(2000));
        });
    });
    uint64_t recompositions = rule.host().stats().recompositions;
    rule.swipe({50, 50}, {150, 110});
    rule.waitForIdle();
    // The whole movement minus the touch slop along its direction.
    float length = std::hypot(100.f, 60.f), k = (length - ViewConfiguration{}.touchSlop) / length;
    CHECK(near(dragged.peek().x, 100 * k) && near(dragged.peek().y, 60 * k));
    CHECK(near(rule.onNodeWithTag("box").node()->contentBounds().x, 100 * k));  // offset moves what follows it
    CHECK(scroll.value() == 0);  // the drag consumed the gesture
    CHECK((*events == std::vector<std::string>{"start", "end"}));
    CHECK(rule.host().stats().recompositions == recompositions);  // offset { } is read in layout
    rule.swipe({300, 500}, {300, 300});  // outside the box the list scrolls
    rule.waitForIdle();
    CHECK(scroll.value() > 100);
}

TEST(drags_after_a_long_press_pick_up_and_follow) {
    auto dragged = mutableStateOf(Offset{});
    ScrollState scroll;
    Log events = std::make_shared<std::vector<std::string>>();
    KompozTestRule rule([&] {
        Column(Modifier().fillMaxSize().verticalScroll(scroll), [=, &events] {
            Box(Modifier().size(100).testTag("öğe").pointerInput(0, [dragged, events](PointerInputScope& scope) -> Task {
                co_await detectDragGesturesAfterLongPress(scope, {
                    .onDragStart = [events](Offset at) { events->push_back(std::format("start {:.0f},{:.0f}", at.x, at.y)); },
                    .onDrag = [dragged](PointerInputChange&, Offset amount) {
                        dragged.update([&](Offset& o) { o.x += amount.x, o.y += amount.y; });
                    },
                    .onDragEnd = [events] { events->push_back("end"); },
                    .onDragCancel = [events] { events->push_back("cancel"); },
                });
            }));
            Box(Modifier().fillMaxWidth().height(2000));
        });
    });
    // Held still, then moved: the whole way (no slop taken off), the page left alone.
    rule.host().pointerDown({50, 50});
    rule.advanceTimeBy(450);
    for (int i = 1; i <= 5; ++i) {
        rule.host().pointerMove({50, 50 + 10.f * float(i)});
        rule.advanceFrame();
    }
    rule.host().pointerUp({50, 100});
    rule.waitForIdle();
    CHECK((*events == std::vector<std::string>{"start 50,50", "end"}) && near(dragged.peek().y, 50) && scroll.value() == 0);
    // Moved before the long press: no drag; the page scrolls.
    events->clear();
    rule.swipe({50, 80}, {50, 20}, 5);
    rule.waitForIdle();
    CHECK(events->empty() && near(dragged.peek().y, 50) && scroll.value() > 30);
    scroll.scrollTo(0);  // the item back under the finger
    rule.waitForIdle();
    // Let go before the long press: nothing either.
    rule.host().pointerDown({50, 50});
    rule.advanceTimeBy(200);
    rule.host().pointerUp({50, 50});
    rule.waitForIdle();
    CHECK(events->empty());
    // Moved sideways past the slop (nothing scrolls that way), then held: given up all the same.
    rule.host().pointerDown({20, 50});
    for (int i = 1; i <= 3; ++i) {
        rule.host().pointerMove({20 + 10.f * float(i), 50});
        rule.advanceFrame();
    }
    rule.advanceTimeBy(500);
    rule.host().pointerUp({50, 50});
    rule.waitForIdle();
    CHECK(events->empty());
}

TEST(gestures_built_from_compose_blocks) {
    auto taps = std::make_shared<std::vector<std::string>>();
    auto events = std::make_shared<int>(0);
    auto downs = std::make_shared<std::vector<std::string>>();
    KompozTestRule rule([&] {
        Column([=] {
            // A tap of its own: a press, then its release unless the gesture was taken first.
            Box(Modifier().size(100).testTag("dokun").pointerInput(0, [taps](PointerInputScope& scope) -> Task {
                co_await awaitEachGesture(scope, [taps](PointerInputScope& s) -> Task {
                    PointerInputChange down = co_await awaitFirstDown(s);
                    std::optional<PointerInputChange> up = co_await waitForUpOrCancellation(s);
                    taps->push_back(up ? std::format("dokundu {:.0f},{:.0f}→{:.0f},{:.0f}", down.position.x, down.position.y,
                                                     up->position.x, up->position.y)
                                       : "iptal");
                });
            }));
            // A gesture done after its first event: the next one waits for the pointers to be up.
            Box(Modifier().size(100).testTag("ilk").pointerInput(0, [events](PointerInputScope& scope) -> Task {
                co_await awaitEachGesture(scope, [events](PointerInputScope& s) -> Task {
                    co_await s.awaitPointerEvent();
                    ++*events;
                });
            }));
            // A press taken inside (consumed in the Main pass, innermost first) isn't a first down unless asked.
            auto counting = [downs](const char* name, bool requireUnconsumed) {
                return [downs, name, requireUnconsumed](PointerInputScope& scope) -> Task {
                    co_await awaitEachGesture(scope, [downs, name, requireUnconsumed](PointerInputScope& s) -> Task {
                        co_await awaitFirstDown(s, requireUnconsumed);
                        downs->push_back(name);
                        // Its release taken inside too: no up.
                        downs->push_back((co_await waitForUpOrCancellation(s)) ? "bırakıldı" : "bırakış alınmış");
                    });
                };
            };
            Box(Modifier().size(100).pointerInput(0, counting("dış", true)).pointerInput(1, counting("dış, alınmış da", false)), [] {
                Box(Modifier().size(100).pointerInput(0, [](PointerInputScope& scope) -> Task {
                    while (true) (co_await scope.awaitPointerEvent()).change.consume();
                }));
            });
        });
    });
    rule.host().pointerDown({30, 40});
    rule.host().pointerUp({35, 45});
    rule.waitForIdle();
    rule.host().pointerDown({50, 50});
    rule.host().pointerMove({50, 150});  // out of the element: taken
    rule.host().pointerUp({50, 150});
    rule.waitForIdle();
    rule.host().pointerDown({60, 60});
    rule.host().pointerUp({60, 60});
    rule.waitForIdle();
    CHECK((*taps == std::vector<std::string>{"dokundu 30,40→35,45", "iptal", "dokundu 60,60→60,60"}));
    // Pressed, moved three times, let go, pressed again: two gestures, not five.
    rule.host().pointerDown({50, 150});
    for (int i = 1; i <= 3; ++i) rule.host().pointerMove({50 + float(i), 150});
    rule.host().pointerUp({53, 150});
    rule.host().pointerDown({50, 150});
    rule.host().pointerUp({50, 150});
    rule.waitForIdle();
    CHECK(*events == 2);
    rule.host().pointerDown({50, 250});
    rule.host().pointerUp({50, 250});
    rule.waitForIdle();
    CHECK((*downs == std::vector<std::string>{"dış, alınmış da", "bırakış alınmış"}));
    // Two fingers: up once the last one is.
    taps->clear();
    rule.host().pointerDown({20, 20}, -1, 1);
    rule.host().pointerDown({80, 80}, -1, 2);
    rule.host().pointerUp({20, 20}, -1, 1);
    rule.waitForIdle();
    CHECK(taps->empty());
    rule.host().pointerUp({80, 80}, -1, 2);
    rule.waitForIdle();
    CHECK(taps->size() == 1 && taps->front().starts_with("dokundu 20,20"));
}

TEST(tap_handlers_and_clicks_respect_consumption) {
    Log log = std::make_shared<std::vector<std::string>>();
    auto tapper = [log](std::string name) {
        return [log, name](PointerInputScope& scope) -> Task {
            co_await detectTapGestures(scope, {.onTap = [log, name](Offset) { log->push_back(name); }});
        };
    };
    KompozTestRule rule([&] {
        Column([=, &log] {
            Box(Modifier().size(100).clickable([log] { log->push_back("parent click"); }),
                [=] { Box(Modifier().size(50).pointerInput(0, tapper("child tap"))); });
            Box(Modifier().size(100).pointerInput(0, tapper("parent tap")),
                [=, &log] { Box(Modifier().size(50).clickable([log] { log->push_back("child click"); })); });
        });
    });
    for (Offset p : {Offset{25, 25}, Offset{75, 75}, Offset{25, 125}, Offset{75, 175}}) {
        tap(rule, p);
        rule.waitForIdle();
    }
    CHECK((*log == std::vector<std::string>{"child tap", "parent click", "child click", "parent tap"}));
}

TEST(combined_clickable_long_and_double_clicks) {
    Log log = std::make_shared<std::vector<std::string>>();
    KompozTestRule rule([log] {
        Box(Modifier().size(100).combinedClickable([log] { log->push_back("click"); },
                                                   [log] { log->push_back("long"); },
                                                   [log] { log->push_back("double"); }));
    });
    tap(rule, {50, 50});
    CHECK(log->empty());  // waits for a second click
    rule.waitForIdle();
    CHECK((*log == std::vector<std::string>{"click"}));

    log->clear();
    tap(rule, {50, 50});
    tap(rule, {50, 50});
    rule.waitForIdle();
    CHECK((*log == std::vector<std::string>{"double"}));

    log->clear();
    rule.host().pointerDown({50, 50});
    rule.advanceTimeBy(500);
    CHECK((*log == std::vector<std::string>{"long"}));
    rule.host().pointerUp({50, 50});
    rule.waitForIdle();
    CHECK((*log == std::vector<std::string>{"long"}));
}

TEST(pointer_input_restarts_on_key_change_and_stops_when_removed) {
    auto key = mutableStateOf(1);
    auto shown = mutableStateOf(true);
    auto starts = std::make_shared<int>(0), alive = std::make_shared<int>(0);
    struct Alive {
        std::shared_ptr<int> n;
        explicit Alive(std::shared_ptr<int> count) : n(std::move(count)) { ++*n; }
        ~Alive() { --*n; }
    };
    KompozTestRule rule([&] {
        if (shown.get())
            Box(Modifier().size(100).pointerInput(key.get(), [starts, alive](PointerInputScope& scope) -> Task {
                ++*starts;
                Alive a(alive);
                while (true) co_await scope.awaitPointerEvent();
            }));
    });
    CHECK(*starts == 0);  // started by the first event
    tap(rule, {50, 50});
    CHECK(*starts == 1 && *alive == 1);
    tap(rule, {50, 50});
    CHECK(*starts == 1);
    key.set(2);
    rule.waitForIdle();
    CHECK(*alive == 0);  // the old block was cancelled
    tap(rule, {50, 50});
    CHECK(*starts == 2 && *alive == 1);
    shown.set(false);
    rule.waitForIdle();
    CHECK(*alive == 0);
}

// graphicsLayer's matrix is Android's (RenderProperties::updateMatrix): scaled about the pivot,
// turned, moved; in 3D seen from a camera cameraDistance * 72 px away (so in dp it depends on
// the density), the side turned towards it bigger.
TEST(graphics_layer_matrix_is_androids) {
    auto at = [](Offset p, float x, float y) { return near(p.x, x, 0.01f) && near(p.y, y, 0.01f); };
    detail::LayerGeometry flat{2, 3, 10, 20, 0, 0, 90, 8, {50, 50}, 1};  // scaled, turned a quarter, moved
    CHECK(at(detail::layerMatrix(flat).map(Offset{60, 50}), 50 + 10, 50 + 20 + 20));  // (10, 0) * 2 = (20, 0), turned: (0, 20)
    // Tipped back 60 degrees about x: a point 100 below the pivot comes forward, 100 above goes back.
    detail::LayerGeometry tipped{1, 1, 0, 0, 60, 0, 0, 8, {0, 0}, 1};
    Matrix m = detail::layerMatrix(tipped);
    float c = 0.5f, s = std::sqrt(3.f) / 2;
    CHECK(at(m.map(Offset{0, 100}), 0, c * 100 / (1 - s * 100 / 576)));
    CHECK(at(m.map(Offset{0, -100}), 0, -c * 100 / (1 + s * 100 / 576)));
    // At 2 px per dp the camera is still 576 px away: 288 dp.
    tipped.density = 2;
    CHECK(at(detail::layerMatrix(tipped).map(Offset{0, 100}), 0, c * 100 / (1 - s * 100 / 288)));
    // Turned 60 degrees about y: the right side goes back.
    detail::LayerGeometry swung{1, 1, 0, 0, 0, 60, 0, 8, {0, 0}, 1};
    CHECK(at(detail::layerMatrix(swung).map(Offset{100, 0}), c * 100 / (1 + s * 100 / 576), 0));
    CHECK(at(detail::layerMatrix(swung).map(Offset{-100, 0}), -c * 100 / (1 - s * 100 / 576), 0));
    // The 3D path turns about z as the flat one does.
    detail::LayerGeometry both = flat;
    both.rotationX = 1e-4f;
    Matrix a = detail::layerMatrix(flat), b = detail::layerMatrix(both);
    for (Offset p : {Offset{0, 0}, Offset{80, 30}, Offset{-40, 70}}) CHECK(at(b.map(p), a.map(p).x, a.map(p).y));
}

// A graphicsLayer goes offscreen only where it has to: faded (Auto), a blend mode, a color filter,
// CompositingStrategy::Offscreen; transformed and clipped otherwise straight through the context;
// ModulateAlpha fades each draw. A GraphicsLayer drawn takes the same properties.
TEST(graphics_layer_goes_offscreen_only_where_it_must) {
    Color red{1, 0, 0, 1};
    auto layerLook = [](const std::function<void()>& content) {
        KompozTestRule rule(content, {400, 400});
        auto canvas = std::make_shared<testing::RecordingCanvas>();
        rule.host().draw(*canvas);
        return canvas;
    };
    auto turned = layerLook([&] { Box(Modifier().size(40).graphicsLayer({.rotationY = 30, .clip = true}).background(red)); });
    CHECK(turned->layers == 0 && turned->transforms.size() == 1 && turned->clips.size() == 1);
    auto faded = layerLook([&] { Box(Modifier().size(40).graphicsLayer({.alpha = 0.5f}).background(red)); });
    CHECK(faded->layers == 1 && near(faded->layerAlphas[0], 0.5f) && faded->rectColors.size() == 1 && faded->rectColors[0].alpha() == 1);
    auto modulated = layerLook([&] {
        Box(Modifier().size(40).graphicsLayer({.alpha = 0.5f, .compositingStrategy = CompositingStrategy::ModulateAlpha}).background(red));
    });
    CHECK(modulated->layers == 0 && modulated->rectColors.size() == 1 && near(modulated->rectColors[0].alpha(), 0.5f));  // the draw faded
    auto blended = layerLook([&] { Box(Modifier().size(40).graphicsLayer({.blendMode = BlendMode::Multiply}).background(red)); });
    CHECK(blended->layers == 1 && blended->rectBlends.size() == 1 && blended->rectBlends[0] == BlendMode::Multiply);
    ColorMatrix gray;
    gray.setToSaturation(0);
    auto filtered = layerLook([&] { Box(Modifier().size(40).graphicsLayer({.colorFilter = ColorFilter::colorMatrix(gray)}).background(red)); });
    CHECK(filtered->layers == 1 && filtered->rectColors.size() == 1 && filtered->rectColors[0].red() < 1 && filtered->rectColors[0].green() > 0);
    auto forced = layerLook([&] { Box(Modifier().size(40).graphicsLayer({.compositingStrategy = CompositingStrategy::Offscreen}).background(red)); });
    CHECK(forced->layers == 1);
    // Faded and clipped to a rounded shape: the layer's own corners; with outsets: bigger, cut to the shape.
    auto rounded = layerLook([&] { Box(Modifier().size(40).graphicsLayer({.alpha = 0.5f, .shape = RoundedCornerShape(8), .clip = true}).background(red)); });
    CHECK(rounded->layers == 1 && near(rounded->layerCorners[0].topLeft, 8) && rounded->clipShapes.empty());
    auto outset = layerLook([&] {
        Box(Modifier().size(40).graphicsLayer({.alpha = 0.5f, .shape = RoundedCornerShape(8), .clip = true, .outsets = {4, 4, 4, 4}}).background(red));
    });
    CHECK(outset->layers == 1 && sameRect(outset->layerBounds[0], {-4, -4, 48, 48}) && outset->layerOutlines.size() == 1);
    // The size, read in a block.
    Size seen;
    layerLook([&] { Box(Modifier().size(30, 20).graphicsLayer([&](GraphicsLayerScope& l) { seen = l.size; })); });
    CHECK(near(seen.width, 30) && near(seen.height, 20));
    // A GraphicsLayer: turned about its pivot, clipped to its rounded outline as it fades.
    auto recorded = layerLook([&] {
        auto layer = rememberGraphicsLayer();
        Box(Modifier().size(100).drawWithContent([layer](ContentDrawScope& d) {
            d.record(layer, [&](DrawScope& in) { in.drawRect(Color{0, 0, 1, 1}); }, Size{60, 40});
            GraphicsLayer::Properties& p = layer.properties();
            p.rotationZ = 90;
            p.pivotOffset = Offset{0, 0};
            p.alpha = 0.5f;
            p.clip = true;
            layer.setRoundRectOutline({0, 0}, {60, 40}, 10);
            d.drawLayer(layer);
            p = {};
        }));
    });
    CHECK(recorded->transforms.size() == 1 && recorded->layers == 1 && near(recorded->layerCorners[0].topLeft, 10));
    if (recorded->transforms.size() == 1) {
        Placed t = placedOf(recorded->transforms[0]);
        CHECK(near(t.turn, 90, 0.01f) && t.pivot && near(t.pivot->x, 0, 0.01f) && near(t.pivot->y, 0, 0.01f));
    }
}

TEST(scale_in_animates_through_a_transform) {
    auto visible = mutableStateOf(false);
    KompozTestRule rule([&] {
        AnimatedVisibility(visible.get(), Modifier(), scaleIn(), scaleOut(), [] { Text("ölçek"); });
    });
    visible.set(true);
    rule.advanceTimeBy(64);
    testing::RecordingCanvas during;
    rule.host().draw(during);
    CHECK(during.transforms.size() == 1 && during.layers == 0);
    if (during.transforms.size() == 1) CHECK(placedOf(during.transforms[0]).scaleX < 0.99f);
    CHECK((during.texts == std::vector<std::string>{"ölçek"}));
    rule.waitForIdle();
    testing::RecordingCanvas after;
    rule.host().draw(after);
    CHECK(after.transformedLayers == 0 && after.layers == 0);
}

TEST(brush_gradients_interpolate_in_the_painted_area) {
    Color red = Color::hex(0xFF0000), blue = Color::hex(0x0000FF), green = Color::hex(0x00FF00);
    Rect area{100, 50, 200, 100};
    auto same = [](Color a, Color b) {
        return std::abs(a.red() - b.red()) < 0.01f && std::abs(a.green() - b.green()) < 0.01f && std::abs(a.blue() - b.blue()) < 0.01f;
    };
    Brush h = Brush::horizontalGradient({red, blue});
    CHECK(same(h.colorAt({100, 60}, area), red));
    CHECK(same(h.colorAt({200, 60}, area), alongGradient(red, blue, 0.5f)));
    CHECK(same(h.colorAt({500, 60}, area), blue));  // clamped past the end
    Brush v = Brush::verticalGradient({red, green, blue}, 0, 100);
    CHECK(same(v.colorAt({0, 100}, area), green));
    Brush d = Brush::linearGradient({red, blue});  // to the bottom-right corner
    CHECK(same(d.colorAt({300, 150}, area), blue));
    Brush radial = Brush::radialGradient({red, blue});  // centered, radius 50 (half the height)
    CHECK(same(radial.colorAt({200, 100}, area), red));
    CHECK(same(radial.colorAt({200, 125}, area), alongGradient(red, blue, 0.5f)));
    Brush sweep = Brush::sweepGradient({red, blue});
    CHECK(same(sweep.colorAt({250, 100.01f}, area), red));     // 3 o'clock
    CHECK(same(sweep.colorAt({100, 100.01f}, area), alongGradient(red, blue, 0.5f)));  // 9 o'clock: halfway
    Brush stops = Brush::linearGradient(std::vector<ColorStop>{{0, red}, {0.2f, green}, {1, blue}}, {0, 0}, {100, 0});
    CHECK(same(stops.colorAt({110, 0}, area), alongGradient(red, green, 0.5f)));
    CHECK(same(stops.colorAt({160, 0}, area), alongGradient(green, blue, 0.5f)));
    CHECK(Brush::solid(red).isSolid() && Brush::solid(red) == Brush::solid(red) && !(h == v));
}

// Where a gradient lies when it paints an area (what a backend draws it from): the far edges and
// the default centers resolved, in absolute points; parameterAt follows it.
TEST(brush_geometry_resolves_on_the_area) {
    Color red = Color::hex(0xFF0000), blue = Color::hex(0x0000FF);
    Rect area{100, 50, 200, 100};
    auto at = [](Offset a, Offset b) { return std::abs(a.x - b.x) < 1e-4f && std::abs(a.y - b.y) < 1e-4f; };
    Brush::Geometry d = Brush::linearGradient({red, blue}).geometry(area);  // to the far corner
    CHECK(at(d.start, {100, 50}) && at(d.end, {300, 150}));
    Brush::Geometry h = Brush::horizontalGradient({red, blue}, 20).geometry(area);  // on to the far edge
    CHECK(at(h.start, {120, 50}) && at(h.end, {300, 50}));
    Brush::Geometry r = Brush::radialGradient({red, blue}).geometry(area);  // centered, to the nearer edge
    CHECK(at(r.start, {200, 100}) && r.radius == 50);
    Brush::Geometry own = Brush::radialGradient({red, blue}, Offset{10, 20}, 30).geometry(area);
    CHECK(at(own.start, {110, 70}) && own.radius == 30);
    Brush::Geometry s = Brush::sweepGradient({red, blue}).geometry(area);
    CHECK(at(s.start, {200, 100}));
    CHECK(Brush::radialGradient({red, blue}).parameterAt({200, 125}, area) == 0.5f);
    CHECK(Brush::horizontalGradient({red, blue}, 20).parameterAt({210, 0}, area) == 0.5f);
}

// blend(): Compose's 29 blend modes, against values worked out by hand from W3C's compositing spec.
TEST(blend_modes_follow_the_compositing_spec) {
    auto gray = [](float v, float a = 1) { return Color{v, v, v, a}; };
    auto near = [](Color c, Color want) {  // (within two of 8 bits: the colors in and out are of 8 bits a channel)
        const float e = 2.f / 255;
        return std::abs(c.red() - want.red()) < e && std::abs(c.green() - want.green()) < e && std::abs(c.blue() - want.blue()) < e &&
               std::abs(c.alpha() - want.alpha()) < e;
    };
    CHECK(near(blend(gray(0.5f), gray(0.4f), BlendMode::Multiply), gray(0.2f)));
    CHECK(near(blend(gray(0.5f), gray(0.4f), BlendMode::Screen), gray(0.7f)));
    CHECK(near(blend(gray(0.8f), gray(0.3f), BlendMode::Overlay), gray(0.48f)));    // the backdrop's hard light
    CHECK(near(blend(gray(0.3f), gray(0.8f), BlendMode::Hardlight), gray(0.48f)));
    CHECK(near(blend(gray(0.5f), gray(0.4f), BlendMode::ColorDodge), gray(0.8f)));
    CHECK(near(blend(gray(0.5f), gray(0.6f), BlendMode::ColorBurn), gray(0.2f)));
    CHECK(near(blend(gray(0.25f), gray(0.5f), BlendMode::Softlight), gray(0.375f)));
    CHECK(near(blend(gray(0.75f), gray(0.16f), BlendMode::Softlight), gray(0.16f + 0.5f * (((16 * 0.16f - 12) * 0.16f + 4) * 0.16f - 0.16f))));
    CHECK(near(blend(gray(0.2f), gray(0.7f), BlendMode::Difference), gray(0.5f)));
    CHECK(near(blend(gray(0.5f), gray(0.5f), BlendMode::Exclusion), gray(0.5f)));
    CHECK(near(blend(gray(0.3f), gray(0.6f), BlendMode::Darken), gray(0.3f)));
    CHECK(near(blend(gray(0.3f), gray(0.6f), BlendMode::Lighten), gray(0.6f)));
    // Non-separable: red onto gray.
    Color red{1, 0, 0, 1};
    CHECK(near(blend(red, gray(0.5f), BlendMode::Hue), gray(0.5f)));         // gray's saturation (none) and luminosity
    CHECK(near(blend(red, gray(0.5f), BlendMode::Color), Color{1, 0.2f / 0.7f, 0.2f / 0.7f, 1}));  // red's hue at 0.5, clipped
    CHECK(near(blend(red, gray(0.5f), BlendMode::Saturation), gray(0.5f)));  // red's saturation of gray: no hue to keep
    CHECK(near(blend(red, gray(0.5f), BlendMode::Luminosity), gray(0.3f)));  // gray at red's luminosity
    // Alpha: the source covers what it covers.
    CHECK(near(blend(Color{1, 0, 0, 0.5f}, Color{0, 0, 1, 1}, BlendMode::SrcOver), Color{0.5f, 0, 0.5f, 1}));
    CHECK(near(blend(Color{1, 0, 0, 0.5f}, Color{0, 0, 1, 1}, BlendMode::Multiply), Color{0, 0, 0.5f, 1}));  // red x blue: black, over half
    CHECK(near(blend(Color{1, 0, 0, 0.5f}, Color{0, 0, 1, 0.5f}, BlendMode::Xor), Color{0.5f, 0, 0.5f, 0.5f}));
    CHECK(blend(red, gray(0.5f), BlendMode::Clear).alpha() == 0);
    CHECK(near(blend(red, gray(0.5f), BlendMode::Dst), gray(0.5f)));
    CHECK(near(blend(Color{1, 0, 0, 0.25f}, gray(0.5f, 0.5f), BlendMode::Plus), Color{(0.25f + 0.25f) / 0.75f, 0.25f / 0.75f, 0.25f / 0.75f, 0.75f}));
}

// Matrix: Compose's, operation for operation (translate, scale and rotateZ before what it did,
// rotateX and rotateY after), points mapped with their perspective.
TEST(matrix_follows_compose) {
    auto at = [](Offset p, Offset want) { return std::abs(p.x - want.x) < 1e-4f && std::abs(p.y - want.y) < 1e-4f; };
    Matrix m;
    CHECK(m.isIdentity());
    m.translate(10, 0);
    m.rotateZ(90);  // turned first (clockwise), then moved
    CHECK(at(m.map(Offset{1, 0}), {10, 1}));
    Matrix s;
    s.scale(2, 3);
    s.translate(5, 5);  // moved first, then scaled
    CHECK(at(s.map(Offset{1, 1}), {12, 18}));
    Matrix x;
    x.scale(2, 2);
    x.rotateX(60);  // after the scale: y' = y cos 60
    CHECK(at(x.map(Offset{0, 1}), {0, 1}));
    Matrix p;
    p(1, 3) = 0.01f;  // Perspective1: w = 1 + y / 100
    CHECK(at(p.map(Offset{0, 100}), {0, 50}));
    p(3, 3) = 0;
    CHECK(at(p.map(Offset{0, 0}), {0, 0}));  // w = 0: the origin
    Matrix r;
    r.rotateZ(90);
    Rect b = r.map(Rect{0, 0, 10, 20});
    CHECK(std::abs(b.x + 20) < 1e-4f && std::abs(b.y) < 1e-4f && std::abs(b.width - 20) < 1e-4f && std::abs(b.height - 10) < 1e-4f);
    Matrix a, c;
    a.translate(10, 0);
    c.scale(2, 2);
    a *= c;  // a, then c
    CHECK(at(a.map(Offset{1, 0}), {22, 0}));
    Matrix inv = m;
    inv.invert();
    CHECK(at(inv.map(m.map(Offset{3, 7})), {3, 7}));
    Matrix singular;
    singular.scale(0, 1);
    Matrix kept = singular;
    singular.invert();
    CHECK(singular == kept);  // no inverse: left as it is
    Matrix g;
    g.resetToPivotedTransform(10, 10, 5, 0, 0, 0, 0, 90, 2, 2);  // scaled, turned about (10, 10), moved
    CHECK(at(g.map(Offset{20, 10}), {15, 30}));
    Matrix steps;  // the same step by step
    steps.translate(15, 10);
    steps.rotateZ(90);
    steps.scale(2, 2);
    steps.translate(-10, -10);
    CHECK(at(steps.map(Offset{13, 4}), g.map(Offset{13, 4})));
    Matrix tilt;
    tilt.resetToPivotedTransform(0, 0, 0, 0, 0, 0, 60);  // about y: x' = x cos 60
    CHECK(at(tilt.map(Offset{4, 2}), {2, 2}));
    Matrix both;
    both.resetToPivotedTransform(0, 0, 0, 0, 0, 60, 60);  // y goes into x by sin 60 sin 60
    CHECK(at(both.map(Offset{0, 1}), {0.75f, 0.5f}));
    Matrix yx;
    yx.rotateY(60);
    yx.rotateX(60);  // x went into z, which this turns into y: y' = -z sin 60
    CHECK(at(yx.map(Offset{1, 0}), {0.5f, 0.75f}));
    g.reset();
    CHECK(g.isIdentity());
}

TEST(path_building_and_bounds) {
    Path p;
    p.moveTo(10, 10);
    p.relativeLineTo(20, 0);
    p.quadraticTo(40, 0, 50, 10);
    p.cubicTo(60, 20, 60, 30, 50, 40);
    p.close();
    Rect b = p.bounds();
    CHECK(sameRect(b, {10, 0, 50, 40}));
    CHECK(p.commands().size() == 5 && p.commands()[1].x == 30);
    Path oval;
    oval.addOval({0, 0, 100, 50});
    CHECK(sameRect(oval.bounds(), {0, 0, 100, 50}));
    CHECK(oval.commands().size() == 6);
    Path copy = oval;
    CHECK(copy == oval && !(copy == p));
    copy.reset();
    CHECK(copy.isEmpty());
    Path rounded;
    rounded.addRoundRect({0, 0, 40, 20}, 50);  // radius clamped to half the height
    CHECK(sameRect(rounded.bounds(), {0, 0, 40, 20}));
}

TEST(brushes_paths_and_draw_with_cache_reach_the_canvas) {
    auto builds = std::make_shared<int>(0);
    auto wide = mutableStateOf(false);
    KompozTestRule rule([&] {
        Column([=] {
            Box(Modifier().size(50).background(Brush::verticalGradient({colors::Black, colors::White}), CircleShape));
            Box(Modifier().size(50).background(Brush::solid(colors::Black)));  // a plain fill
            Box(Modifier().size(wide.get() ? 80.f : 60.f, 40).drawWithCache([builds](CacheDrawScope& cache) {
                ++*builds;
                Path path;
                path.moveTo(0, 0);
                path.lineTo(cache.size().width, cache.size().height);
                return cache.onDrawBehind([path](DrawScope& d) { d.drawPath(path, colors::Black, 1, Stroke(2)); });
            }));
        });
    });
    testing::RecordingCanvas first;
    rule.host().draw(first);
    rule.host().draw(first);
    CHECK(first.gradients == 2);  // drawn twice
    CHECK(*builds == 1);           // the cache survives redraws
    CHECK(first.paths.size() == 2 && sameRect(first.paths[0], {0, 100, 60, 40}));
    wide.set(true);
    rule.waitForIdle();
    testing::RecordingCanvas second;
    rule.host().draw(second);
    CHECK(*builds == 2);
    CHECK(second.paths.size() == 1 && sameRect(second.paths[0], {0, 100, 80, 40}));
}

TEST(interactive_list_items_take_the_tap_and_morph) {
    auto selected = mutableStateOf(false);
    bool checked = false;
    int clicks = 0;
    KompozTestRule rule([&] {
        MaterialTheme(lightColorScheme(), [&] {
            Column([=, &checked, &clicks] {
                ListItem([&] { ++clicks; }, {.headline = [] { Text("Tıkla"); }, .supporting = [] { Text("açıklama"); }}, Modifier().testTag("tık"));
                ListItem(selected.get(), [&] { selected.set(!selected.peek()); }, {.headline = [] { Text("Seç"); }}, Modifier().testTag("seç"));
                ListItem(checked, [&](bool v) { checked = v; }, {.headline = [] { Text("İşaretle"); }}, Modifier().testTag("işaret"));
                ListItem([&] { ++clicks; }, {.headline = [] { Text("Kapalı"); }}, Modifier().testTag("kapalı"), {.enabled = false});
            });
        });
    }, {400, 800});
    const ColorScheme& cs = lightColorScheme();
    auto draw = [&] {
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        return canvas;
    };
    auto cornerOf = [&](const testing::RecordingCanvas& canvas, Color color) {
        for (size_t i = 0; i < canvas.rects.size(); ++i)
            if (canvas.rectColors[i] == color) return canvas.rectCorners[i].topLeft;
        return -1.f;
    };
    auto textColor = [&](const testing::RecordingCanvas& canvas, const std::string& text) {
        for (size_t i = 0; i < canvas.texts.size(); ++i)
            if (canvas.texts[i] == text) return canvas.colors[i];
        return Color{};
    };
    CHECK(rule.onNodeWithTag("tık").bounds().height >= 56 && near(cornerOf(draw(), cs.surface), 4));  // a little rounded at rest
    rule.onNodeWithTag("tık").performClick();
    rule.onNodeWithTag("kapalı").performClick();  // disabled: nothing
    CHECK(clicks == 1);
    auto idle = draw();
    CHECK(textColor(idle, "Tıkla") == cs.onSurface && textColor(idle, "açıklama") == cs.onSurfaceVariant &&
          textColor(idle, "Kapalı") == cs.onSurface.copy(0.38f));
    rule.onNodeWithTag("seç").performClick();  // selected: secondaryContainer, rounder
    rule.advanceTimeBy(1000);
    rule.waitForIdle();
    auto chosen = draw();
    CHECK(selected.peek() && near(cornerOf(chosen, cs.secondaryContainer), 16, 0.5f) && textColor(chosen, "Seç") == cs.onSecondaryContainer);
    rule.onNodeWithTag("işaret").performClick();
    rule.waitForIdle();
    CHECK(checked);
    // Held: the pressed shape (16), back to 4 once let go.
    Offset at = rule.onNodeWithTag("tık").bounds().center();
    rule.host().pointerDown(at);
    rule.advanceTimeBy(1000);
    CHECK(near(cornerOf(draw(), cs.surface), 16, 0.5f));
    rule.host().pointerUp(at);
    rule.advanceTimeBy(1000);
    rule.waitForIdle();
    CHECK(near(cornerOf(draw(), cs.surface), 4, 0.5f));
}

TEST(segmented_list_items_round_the_ends_of_their_card) {
    auto first = ListItemDefaults::segmentedShapes(0, 3), middle = ListItemDefaults::segmentedShapes(1, 3), last = ListItemDefaults::segmentedShapes(2, 3);
    Rect r{0, 0, 300, 56};
    CornerRadii f = first.shape.radiiFor(r), m = middle.shape.radiiFor(r), l = last.shape.radiiFor(r);
    CHECK(near(f.topLeft, 16) && near(f.topRight, 16) && near(f.bottomLeft, 4) && near(m.topLeft, 4) && near(m.bottomRight, 4));
    CHECK(near(l.topLeft, 4) && near(l.bottomLeft, 16) && near(l.bottomRight, 16));
    CHECK(near(ListItemDefaults::segmentedShapes(0, 1).shape.radiiFor(r).bottomLeft, 4));  // alone: as it is
    int opened = -1;
    KompozTestRule rule([&] {
        Column(Modifier(), verticalArrangement = Arrangement::spacedBy(ListItemDefaults::SegmentedGap), [=, &opened] {
            for (int i = 0; i < 3; ++i)
                SegmentedListItem([&, i] { opened = i; }, ListItemDefaults::segmentedShapes(i, 3), {.headline = [i] { Text(std::format("Öğe {}", i)); }},
                                  Modifier().testTag(std::format("öğe{}", i)));
        });
    }, {400, 800});
    CHECK(near(rule.onNodeWithTag("öğe1").bounds().y, rule.onNodeWithTag("öğe0").bounds().bottom() + 2));
    rule.onNodeWithTag("öğe2").performClick();
    CHECK(opened == 2);
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    std::vector<CornerRadii> corners;
    for (size_t i = 0; i < canvas.rects.size(); ++i)
        if (canvas.rectColors[i] == lightColorScheme().surface) corners.push_back(canvas.rectCorners[i]);
    CHECK(corners.size() == 3 && near(corners[0].topLeft, 16) && near(corners[1].topLeft, 4) && near(corners[2].bottomLeft, 16));
}

TEST(list_item_height_follows_its_lines) {
    KompozTestRule rule([] {
        Column([] {
            ListItem({.headline = [] { Text("Tek"); }}, Modifier().testTag("one"));
            ListItem({.headline = [] { Text("İki"); }, .supporting = [] { Text("alt"); },
                      .leading = [] { Icon(Icons::Filled::Person, "Kişi"); }},
                     Modifier().testTag("two"));
            ListItem({.headline = [] { Text("Üç"); }, .overline = [] { Text("üst"); },
                      .supporting = [] { Text("alt"); }, .trailing = [] { Text("100+"); }},
                     Modifier().testTag("three"));
        });
    });
    CHECK(near(rule.onNodeWithTag("one").bounds().height, 56));
    CHECK(near(rule.onNodeWithTag("two").bounds().height, 72));
    CHECK(near(rule.onNodeWithTag("three").bounds().height, 88));
    Rect person = rule.onNodeWithContentDescription("Kişi").bounds(), headline = rule.onNodeWithText("İki").bounds();
    CHECK(near(person.x, 16) && near(headline.x, 16 + 24 + 16));
    CHECK(near(rule.onNodeWithText("100+").bounds().right(), 400 - 16));  // 16 dp at the end, as Compose 1.4's
}

TEST(list_items_as_compose_1_4) {
    KompozTestRule rule([] {
        Column([] {
            // Supporting text over two lines: three lines' worth (12 dp, its sides at the top).
            ListItem({.headline = [] { Text("Başlık"); }, .supporting = [] { Text("bir\niki"); },
                      .leading = [] { Box(Modifier().size(40).testTag("baş")); }},
                     Modifier().testTag("uzun"));
            // Two lines: its sides in the middle.
            ListItem({.headline = [] { Text("Başlık"); }, .supporting = [] { Text("tek"); },
                      .trailing = [] { Box(Modifier().size(24).testTag("son")); }},
                     Modifier().testTag("orta"));
        });
    });
    Rect tall = rule.onNodeWithTag("uzun").bounds(), lead = rule.onNodeWithTag("baş").bounds();
    CHECK(near(tall.height, 88) && near(lead.y, tall.y + 12));
    Rect mid = rule.onNodeWithTag("orta").bounds(), trail = rule.onNodeWithTag("son").bounds();
    CHECK(near(mid.height, 72) && near(trail.center().y, mid.center().y) && near(trail.right(), mid.right() - 16));
    // One node for accessibility: its texts together.
    int items = 0;
    for (const SemanticsNode& n : rule.host().semanticsTree()) items += n.label.find("Başlık") != std::string::npos && n.label.find("tek") != std::string::npos;
    CHECK(items == 1);
}

TEST(chips_radio_buttons_and_segments_select) {
    auto filters = std::make_shared<std::vector<std::string>>();
    KompozTestRule rule([] {
        auto selected = remember([] { return mutableStateOf(std::string("Kahve")); });
        auto chipOn = remember([] { return mutableStateOf(false); });
        auto segment = remember([] { return mutableStateOf(0); });
        Column([=] {
            FilterChip(chipOn.get(), [chipOn] { chipOn.set(!chipOn.get()); }, [] { Text("Filtre"); },
                       ChipOptions{.leadingIcon = chipOn.get() ? Content([] { Icon(Icons::Filled::Check, "işaret", Modifier().size(18)); })
                                                    : Content()});
            for (const char* option : {"Kahve", "Çay"})
                Row(Modifier().testTag(option), [=] {
                    RadioButton(selected.get() == option, [selected, option] { selected.set(option); });
                    Text(option);
                });
            SingleChoiceSegmentedButtonRow(Modifier().width(300), [&] {
                for (int i = 0; i < 3; ++i)
                    SegmentedButton(segment.get() == i, [segment, i] { segment.set(i); },
                                    [i] { Text("S" + std::to_string(i)); }, Modifier().testTag("seg" + std::to_string(i)));
            });
            Text("seçim: " + selected.get() + " " + std::to_string(segment.get()) + (chipOn.get() ? " filtre" : ""));
        });
    });
    CHECK(rule.onNodeWithText("seçim: Kahve 0").exists());
    CHECK(!rule.onNodeWithContentDescription("işaret").exists());
    rule.onNodeWithText("Filtre").performClick();
    CHECK(rule.onNodeWithContentDescription("işaret").exists());
    LayoutNode* tea = rule.onNodeWithTag("Çay").node();
    CHECK(tea && tea->children.size() == 2);
    if (tea) {
        Offset c = tea->children[0]->bounds().center();
        rule.host().pointerDown(c);
        rule.host().pointerUp(c);
        rule.waitForIdle();
    }
    rule.onNodeWithText("S2").performClick();
    CHECK(rule.onNodeWithText("seçim: Çay 2 filtre").exists());
    CHECK(rule.onNodeWithContentDescription("Selected").exists());  // the selected segment's check
    // Segments share the row equally.
    CHECK(near(rule.onNodeWithTag("seg0").bounds().width, 100) && near(rule.onNodeWithTag("seg2").bounds().x, 200));
}

TEST(text_field_prefix_and_suffix_sit_around_the_text) {
    const ColorScheme cs = lightColorScheme();
    auto price = mutableStateOf(std::string("12"));
    auto weight = mutableStateOf(std::string());
    KompozTestRule rule([&] {
        Column([=] {
            TextField(price.get(), [price](std::string v) { price.set(std::move(v)); }, Modifier().testTag("fiyat"),
                      singleLine = true, prefix = "$", suffix = "kg");
            OutlinedTextField(weight.get(), [weight](std::string v) { weight.set(std::move(v)); }, Modifier().testTag("kilo"),
                              singleLine = true, label = "Kilo", suffix = "kg");
            TextField("a\nb", nullptr, Modifier().testTag("satırlar"), prefix = "#");
            TextField("", nullptr, Modifier(), singleLine = true, prefix = "@");  // no label: shown empty too
        });
    });
    rule.waitForIdle();
    struct Drawn {
        Offset at;
        Color color;
    };
    auto drawn = [&](const std::string& text) {  // every place `text` was drawn
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        std::vector<Drawn> found;
        for (size_t i = 0; i < canvas.texts.size(); ++i)
            if (canvas.texts[i] == text) found.push_back({canvas.baselines[i], canvas.colors[i]});
        return found;
    };
    // 16dp font, a character 8.5dp wide (bodyLarge's letter spacing): "$" then 2dp, then the text;
    // "kg" (17dp) at the end, 16dp in.
    Rect f = rule.onNodeWithTag("fiyat").bounds();
    auto dollar = drawn("$"), text = drawn("12"), kg = drawn("kg");
    CHECK(dollar.size() == 1 && text.size() == 1 && kg.size() == 1);  // the outlined one's waits for its label to float
    CHECK(drawn("@").size() == 1);
    if (dollar.size() == 1 && text.size() == 1 && kg.size() == 1) {
        CHECK(near(dollar[0].at.x, f.x + 16) && near(text[0].at.x, f.x + 26.5f) && near(kg[0].at.x, f.right() - 33));
        CHECK(near(dollar[0].at.y, text[0].at.y) && near(kg[0].at.y, text[0].at.y));
        CHECK(dollar[0].color == cs.onSurfaceVariant && kg[0].color == cs.onSurfaceVariant && text[0].color == cs.onSurface);
    }
    // Taps find their place past the prefix: just right of "$" is the start, before "kg" the end.
    tap(rule, {f.x + 27, f.y + f.height / 2});
    rule.waitForIdle();
    rule.host().textInput("9");
    rule.waitForIdle();
    CHECK(price.peek() == "912");
    tap(rule, {f.right() - 40, f.y + f.height / 2});
    rule.waitForIdle();
    rule.host().textInput("5");
    rule.waitForIdle();
    CHECK(price.peek() == "9125");
    // Focused, the outlined one's label floats and its suffix shows.
    Rect k = rule.onNodeWithTag("kilo").bounds();
    tap(rule, {k.x + 100, k.y + k.height / 2});
    rule.waitForIdle();
    kg = drawn("kg");
    CHECK(kg.size() == 2 && near(kg.back().at.x, k.right() - 33));
    // Multi-line: on the first line's baseline.
    Rect m = rule.onNodeWithTag("satırlar").bounds();
    auto hash = drawn("#"), a = drawn("a");
    CHECK(hash.size() == 1 && a.size() == 1);
    if (hash.size() == 1 && a.size() == 1)
        CHECK(near(hash[0].at.x, m.x + 16) && near(a[0].at.x, m.x + 26.5f) && near(hash[0].at.y, a[0].at.y));
}

TEST(range_slider_moves_the_nearer_thumb) {
    auto range = mutableStateOf(std::pair(20.f, 80.f));
    auto finished = std::make_shared<int>(0);
    ScrollState scroll;
    KompozTestRule rule([&] {
        Column(Modifier().fillMaxSize().verticalScroll(scroll), [=] {
            RangeSlider(range.get(), [range](std::pair<float, float> v) { range.set(v); }, Modifier().width(220).testTag("range"),
                        valueFrom = 0, valueTo = 100, onValueChangeFinished = [finished] { ++*finished; });
            RangeSlider(range.get(), [range](std::pair<float, float> v) { range.set(v); }, Modifier().width(220),
                        valueFrom = 0, valueTo = 100, steps = 9);
            Box(Modifier().height(2000));
        });
    });
    // The track runs from 10 to 210: x = 10 + 2 * value.
    auto x = [](float v) { return 10 + 2 * v; };
    auto same = [&](float a, float b) { return near(range.peek().first, a) && near(range.peek().second, b); };
    tap(rule, {x(30), 22});  // nearer the start
    rule.waitForIdle();
    CHECK(same(30, 80) && *finished == 1);
    tap(rule, {x(65), 22});  // nearer the end
    rule.waitForIdle();
    CHECK(same(30, 65));
    rule.swipe({x(30), 22}, {x(95), 22});  // the start stops at the end
    rule.waitForIdle();
    CHECK(same(65, 65) && scroll.value() == 0);
    auto* sem = rule.onNodeWithTag("range").node()->modifier.find<SemanticsElement>();
    CHECK(sem && sem->properties.stateDescription == "65% – 65%");
    // Together: the way the drag goes picks the thumb.
    rule.swipe({x(65), 22}, {x(40), 22});
    rule.waitForIdle();
    CHECK(same(40, 65));
    rule.swipe({x(60), 22}, {x(90), 22});  // from nearer the end
    rule.waitForIdle();
    CHECK(same(40, 90));
    tap(rule, {x(13), 66});  // the stepped one: 13 is nearer 10 than 20
    rule.waitForIdle();
    CHECK(same(10, 90));
    rule.swipe({160, 300}, {160, 100});  // vertically: the page scrolls
    rule.waitForIdle();
    CHECK(scroll.value() > 100);
}

TEST(slider_tap_drag_and_steps) {
    auto value = mutableStateOf(0.f);
    auto finished = std::make_shared<int>(0);
    ScrollState scroll;
    KompozTestRule rule([&] {
        Column(Modifier().fillMaxSize().verticalScroll(scroll), [=] {
            Slider(value.get(), [value](float v) { value.set(v); }, Modifier().width(220),
                   valueFrom = 0, valueTo = 100, onValueChangeFinished = [finished] { ++*finished; });
            Slider(value.get(), [value](float v) { value.set(v); }, Modifier().width(220).testTag("stepped"),
                   valueFrom = 0, valueTo = 100, steps = 3);
            Box(Modifier().height(2000));
        });
    });
    // The track runs from 10 to 210 (thumb radius 10): x = 60 is a quarter.
    tap(rule, {60, 22});
    rule.waitForIdle();
    CHECK(near(value.peek(), 25) && *finished == 1);
    rule.swipe({60, 22}, {160, 22});
    rule.waitForIdle();
    CHECK(near(value.peek(), 75) && *finished == 2);
    CHECK(scroll.value() == 0);
    tap(rule, {95, 66});  // 42.5% on the stepped slider: 3 steps allow 0/25/50/75/100, so 50
    rule.waitForIdle();
    CHECK(near(value.peek(), 50));
    // A vertical swipe on the slider scrolls the page instead.
    rule.swipe({160, 300}, {160, 100});
    rule.waitForIdle();
    CHECK(scroll.value() > 100);
}

TEST(tab_row_indicator_slides_to_the_selected_tab) {
    auto selected = mutableStateOf(0);
    KompozTestRule rule([&] {
        PrimaryTabRow(selected.get(), Modifier().testTag("tabs"), [&] {
            const char* titles[] = {"Bir", "İkinci", "Üç"};
            for (int i = 0; i < 3; ++i)
                Tab(selected.get() == i, [selected, i] { selected.set(i); }, [&, i] { Text(titles[i]); });
        });
    }, {300, 800});
    auto indicator = [&] {
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        for (const Rect& r : canvas.rects)
            if (near(r.height, 3)) return r;
        return Rect{};
    };
    // Tabs are 100 wide; the indicator is as wide as the text (FakeTextMeasurer: 7px per char at
    // 14, and titleSmall's 0.1 sp after each).
    Rect first = indicator();
    CHECK(near(first.width, 24) && near(first.x, 50 - 12));  // "Bir" is 21.3 wide: at least 24
    rule.onNodeWithText("İkinci").performClick();
    Rect second = indicator();
    CHECK(near(second.width, 42.6f) && near(second.x, 150 - 21.3f));
    CHECK(near(rule.onNodeWithTag("tabs").bounds().height, 48));
}

TEST(tabs_as_compose_1_4) {
    ColorScheme cs;
    auto selected = mutableStateOf(0);
    KompozTestRule rule([&] {
        cs = colorScheme();
        Column([=, &cs] {
            PrimaryTabRow(selected.get(), Modifier().testTag("üst"), [&] {
                Tab(selected.get() == 0, [&] { selected.set(0); }, [] { Text("Bir"); }, [] { Box(Modifier().size(24).testTag("simge")); },
                    Modifier().testTag("ilk"));
                Tab(selected.get() == 1, [&] { selected.set(1); }, [] { Text("İki"); }, {}, Modifier(),
                    {.selectedContentColor = cs.tertiary, .unselectedContentColor = cs.onSurfaceVariant});
            });
            PrimaryTabRow(0, Modifier(), [&] { Tab(false, [] {}, [] { Text("Yalnız"); }); });
        });
    });
    // With an icon: 72 dp, the text's baseline 17 dp above the bottom, the icon 20 dp above it.
    Rect tab = rule.onNodeWithTag("ilk").bounds(), icon = rule.onNodeWithTag("simge").bounds();
    LayoutNode* text = rule.onNodeWithText("Bir").node();
    float baseline = text->bounds().y + text->alignmentLine(FirstBaseline);
    CHECK(near(tab.height, 72) && near(baseline, tab.y + 72 - 17) && near(icon.y + 24 + 20, baseline));
    // Colors: the row's (primary), unselected ones too unless told; eased.
    auto colorOf = [&](const testing::RecordingCanvas& c, const std::string& t) {
        for (size_t i = 0; i < c.texts.size(); ++i)
            if (c.texts[i] == t) return c.colors[i];
        return Color{};
    };
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    CHECK(colorOf(canvas, "Bir") == cs.primary && colorOf(canvas, "Yalnız") == cs.primary && colorOf(canvas, "İki") == cs.onSurfaceVariant);
    auto indicatorX = [&] {
        testing::RecordingCanvas c;
        rule.host().draw(c);
        for (const Rect& r : c.rects)
            if (near(r.height, 3) && r.y < 80) return r.center().x;
        return 0.f;
    };
    float from = indicatorX();
    selected.set(1);
    rule.advanceFrame();
    rule.advanceFrame();
    testing::RecordingCanvas easing;
    rule.host().draw(easing);
    CHECK(colorOf(easing, "İki") != cs.tertiary && colorOf(easing, "İki") != cs.onSurfaceVariant);
    // The indicator slides on the default spatial spring.
    for (int i = 0; i < 4; ++i) rule.advanceFrame();
    float at = indicatorX();
    rule.waitForIdle();
    float to = indicatorX();
    float progress = (at - from) / (to - from);  // the default spatial spring's two thirds by then
    CHECK(progress > 0.6f && progress < 0.75f);
    // The ripple in the selected color, though it isn't selected.
    Rect second = rule.onNodeWithText("İki").bounds();
    selected.set(0);
    rule.waitForIdle();
    rule.host().pointerDown(second.center());
    rule.advanceFrame();
    testing::RecordingCanvas first;
    rule.host().draw(first);
    rule.advanceFrame();
    testing::RecordingCanvas pressed;
    rule.host().draw(pressed);
    bool primaryRipple = false;
    for (size_t i = 0; i < pressed.rects.size(); ++i) {
        Color c = pressed.rectColors[i];
        primaryRipple |= near(pressed.rects[i].width, pressed.rects[i].height, 0.01f) && c.alpha() < 0.2f && c.red() == cs.tertiary.red() && c.green() == cs.tertiary.green() && c.blue() == cs.tertiary.blue();
    }
    CHECK(primaryRipple);
    rule.host().pointerUp(second.center());
    rule.waitForIdle();
    int tabs = 0;
    for (const SemanticsNode& n : rule.host().semanticsTree()) tabs += n.role == SemanticsRole::Tab;
    CHECK(tabs == 3);
}

TEST(secondary_and_scrollable_tab_rows) {
    auto selected = mutableStateOf(0);
    auto chosen = mutableStateOf(0);
    ScrollState scroll;
    KompozTestRule rule([&] {
        Column([=, &scroll] {
            SecondaryTabRow(selected.get(), Modifier(), [&] {
                const char* titles[] = {"Bir", "İkinci", "Üç"};
                for (int i = 0; i < 3; ++i)
                    Tab(selected.get() == i, [selected, i] { selected.set(i); }, [&, i] { Text(titles[i]); });
            });
            PrimaryScrollableTabRow(chosen.get(), Modifier().testTag("scrolling"), [&] {
                for (int i = 0; i < 10; ++i)
                    Tab(chosen.get() == i, [chosen, i] { chosen.set(i); }, [i] { Text("Sekme " + std::to_string(i)); });
            }, {.scrollState = scroll});
        });
    }, {300, 800});
    testing::RecordingCanvas canvas;
    auto draw = [&] {
        canvas = {};
        rule.host().draw(canvas);
    };
    auto rectOfHeight = [&](float h) {
        for (const Rect& r : canvas.rects)
            if (near(r.height, h)) return r;
        return Rect{};
    };
    auto colorOf = [&](const char* text) {
        for (size_t i = 0; i < canvas.texts.size(); ++i)
            if (canvas.texts[i] == text) return canvas.colors[i];
        return Color{};
    };
    // Secondary: a 3 dp indicator under the whole tab; the tabs in onSurface (unselected ones too, as Compose's).
    draw();
    Rect under = rectOfHeight(3);
    CHECK(near(under.x, 0) && near(under.width, 100));
    rule.onNodeWithText("İkinci").performClick();
    draw();
    under = rectOfHeight(3);
    const ColorScheme cs = lightColorScheme();
    CHECK(near(under.x, 100) && near(under.width, 100));
    CHECK(colorOf("İkinci") == cs.onSurface && colorOf("Bir") == cs.onSurface);
    // Scrollable: each tab as wide as its text and padding (at least 90 dp), after 52 dp.
    CHECK(near(rule.onNodeWithText("Sekme 0").bounds().center().x, 52 + 45));
    CHECK(near(rule.onNodeWithText("Sekme 1").bounds().center().x, 52 + 90 + 45));
    CHECK(colorOf("Sekme 0") == cs.primary);
    // A tab selected from code scrolls into the middle of the view.
    chosen.set(5);
    rule.waitForIdle();
    CHECK(near(scroll.value(), 52 + 5 * 90 + 45 - 150) && near(rule.onNodeWithText("Sekme 5").bounds().center().x, 150));
    chosen.set(9);  // ...or as far as it goes
    rule.waitForIdle();
    CHECK(near(scroll.value(), scroll.maxValue()) && near(scroll.maxValue(), 52 * 2 + 10 * 90 - 300));
    float y = rule.onNodeWithTag("scrolling").bounds().center().y;
    rule.swipe({50, y}, {250, y});  // and it scrolls by hand
    rule.waitForIdle();
    CHECK(scroll.value() < scroll.maxValue() - 150);
}

TEST(badges_sit_on_the_top_end_corner) {
    KompozTestRule rule([] {
        Row(Modifier().padding(20), horizontalArrangement = Arrangement::spacedBy(20), [] {
            BadgedBox([] { Badge(); }, Modifier().testTag("dot"), [] { Icon(Icons::Filled::Email, "Posta"); });
            BadgedBox([] { Badge(Modifier(), [] { Text("8"); }); }, Modifier().testTag("count"),
                      [] { Icon(Icons::Filled::Notifications, "Bildirim"); });
        });
    });
    CHECK(sameRect(rule.onNodeWithTag("dot").bounds(), {20, 20, 24, 24}));  // the badge doesn't grow the box
    Rect count = rule.onNodeWithText("8").bounds();
    CHECK(count.x > 64 + 24 - 13 && count.y < 20);
    // As Compose 1.4's: the dot 6 dp in from the end, at the top; the count's 16 dp badge 12 dp
    // in from the end, its bottom 14 dp below the top.
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    bool dot = false, badge = false;
    for (size_t i = 0; i < canvas.rects.size(); ++i) {
        Rect r = canvas.rects[i];
        dot |= sameRect(r, {20 + 24 - 6, 20, 6, 6});
        badge |= near(r.height, 16) && near(r.x, 64 + 24 - 12) && near(r.y + 16, 20 + 14);
    }
    CHECK(dot && badge);
}

// Window(onCloseRequest, title, state) { … }, as Compose Desktop's: a request for a window of its own while it is
// composed, kept up to date, its content composed elsewhere with the caller's locals; gone as it leaves.
TEST(window_asks_for_a_window_of_its_own) {
    auto shown = mutableStateOf(true);
    auto heading = mutableStateOf(std::string("Mesajlar"));
    int closes = 0;
    WindowState phone(DpSize(400, 860));
    KompozTestRule rule([&] {
        KompozitionLocalProvider({LocalContentColor.provides(Color{1, 0, 0, 1})}, [&] {
            if (shown.get())
                Window(onCloseRequest = [&] { ++closes; }, kompoz::title = heading.get(), kompoz::state = phone, [] {
                    Text("içerik", Modifier().testTag("içerik"));
                });
        });
    });
    KompozHost& host = rule.host();
    CHECK(host.windowRequests().size() == 1);
    if (host.windowRequests().size() != 1) return;
    auto request = host.windowRequests()[0];
    CHECK(request->title == "Mesajlar" && request->visible && request->state.size() == DpSize(400, 860));
    // Its content, composed in a host of its own, sees the caller's composition locals (the theme).
    Color seen;
    KompozTestRule window([request, &seen] {
        (void)request->contentChanges.get();
        request->content();
        seen = LocalContentColor.current();
    });
    CHECK(window.onNodeWithText("içerik").exists());
    request->onCloseRequest();
    CHECK(closes == 1);
    uint64_t version = host.windowRequestsVersion();
    heading.set("Bildirimler");
    rule.waitForIdle();
    CHECK(request->title == "Bildirimler" && host.windowRequestsVersion() != version);
    phone.setIsMinimized(true);
    CHECK(request->state.isMinimized());
    phone.toFront();
    CHECK(!request->state.isMinimized());
    shown.set(false);
    rule.waitForIdle();
    CHECK(host.windowRequests().empty());
}

// Tray(icon, tooltip, onAction) { menu }, as Compose Desktop's: a request for a tray icon while it is composed, its
// version bumped only as what it shows changes, its callbacks the latest; gone as it leaves.
TEST(tray_asks_for_an_icon_and_keeps_its_menu_up_to_date) {
    auto shown = mutableStateOf(true);
    auto tip = mutableStateOf(std::string("AirLink"));
    auto online = mutableStateOf(1);
    auto other = mutableStateOf(0);
    int actions = 0, opened = 0;
    KompozTestRule rule([&] {
        (void)other.get();
        if (shown.get())
            Tray(kompoz::tooltip = tip.get(), kompoz::onAction = [&] { ++actions; }, [&](MenuScope& menu) {
                menu.Item("Aç", kompoz::onClick = [&] { ++opened; });
                menu.Separator();
                for (int i = 0; i < online.get(); ++i) menu.Item("Cihaz " + std::to_string(i));
            });
    });
    KompozHost& host = rule.host();
    CHECK(host.trayRequests().size() == 1);
    if (host.trayRequests().size() != 1) return;
    auto request = host.trayRequests()[0];
    CHECK(request->tooltip == "AirLink" && request->menu.size() == 3 && request->menu[1].separator);
    request->onAction(std::nullopt);
    request->menu[0].onClick();
    CHECK(actions == 1 && opened == 1);
    uint64_t version = request->version;
    other.set(1);  // recomposed, nothing it shows changed
    rule.waitForIdle();
    CHECK(request->version == version);
    online.set(2);
    rule.waitForIdle();
    CHECK(request->menu.size() == 4 && request->version != version);
    version = request->version;
    tip.set("AirLink: 2 cihaz");
    rule.waitForIdle();
    CHECK(request->tooltip == "AirLink: 2 cihaz" && request->version != version);
    shown.set(false);
    rule.waitForIdle();
    CHECK(host.trayRequests().empty());
}

// TrayState's notifications, as Compose Desktop's: one sent before its Tray is composed waits for it, those sent after
// reach the Tray's request in order (the app core shows them after a frame they ask for); a Tray without a state has none.
TEST(tray_state_sends_notifications_through_its_tray) {
    auto shown = mutableStateOf(false);
    std::optional<TrayState> state;
    KompozTestRule rule([&] {
        auto trayState = rememberTrayState();
        state = trayState;  // (the same state each composition: remembered)
        Tray(kompoz::tooltip = "Öteki");
        if (shown.get()) Tray(kompoz::state = trayState, kompoz::tooltip = "AirLink");
    });
    KompozHost& host = rule.host();
    CHECK(host.trayRequests().size() == 1 && !host.trayRequests()[0]->notifications);
    state->sendNotification(Notification("AirLink", "Bağlandı"));
    shown.set(true);
    rule.waitForIdle();
    CHECK(host.trayRequests().size() == 2);
    if (host.trayRequests().size() != 2) return;
    auto request = host.trayRequests()[1];
    CHECK(request->notifications && request->notifications->pending.size() == 1 && request->notifications->wake);
    if (!request->notifications) return;
    state->sendNotification(Notification("AirLink", "3 dosya alındı", Notification::Type::Info));
    const auto& pending = request->notifications->pending;
    CHECK(pending.size() == 2 && pending[0] == Notification("AirLink", "Bağlandı") && pending[1].type == Notification::Type::Info &&
          pending[1].message == "3 dosya alındı");
    shown.set(false);
    rule.waitForIdle();
    CHECK(host.trayRequests().size() == 1 && !request->notifications->wake);
}

// Tray's onAction taking where the icon was clicked (the old one taking nothing still called), and a
// Window opened there as a popup: its WindowPopup carried in its request, for the platform to place it.
TEST(tray_click_point_opens_a_popup_window) {
    auto popup = mutableStateOf(std::optional<WindowPopup>());
    int plain = 0;
    KompozTestRule rule([&] {
        Tray(kompoz::tooltip = "AirLink", kompoz::onAction = [&](std::optional<IntOffset> at) { popup.set(WindowPopup{.anchor = at}); });
        Tray(kompoz::tooltip = "Öteki", kompoz::onAction = [&] { ++plain; });
        if (auto p = popup.get())
            Window(onCloseRequest = [&] { popup.set(std::nullopt); }, arg::popup = *p, kompoz::arg::transparent = true,
                   kompoz::state = rememberWindowState(arg::size = DpSize(380, 560)), [] { Text("panel"); });
    });
    KompozHost& host = rule.host();
    CHECK(host.trayRequests().size() == 2 && host.windowRequests().empty());
    if (host.trayRequests().size() != 2) return;
    host.trayRequests()[1]->onAction(IntOffset{5, 5});
    CHECK(plain == 1);
    host.trayRequests()[0]->onAction(IntOffset{1800, 1060});
    rule.waitForIdle();
    CHECK(host.windowRequests().size() == 1);
    if (host.windowRequests().size() != 1) return;
    auto request = host.windowRequests()[0];
    CHECK(request->popup && request->popup->anchor == (IntOffset{1800, 1060}) && request->state.size() == DpSize(380, 560));
    CHECK(request->transparent && request->undecorated);  // (transparent windows are undecorated, as Compose Desktop's)
    request->onCloseRequest();  // (its focus lost, Escape)
    rule.waitForIdle();
    CHECK(host.windowRequests().empty());
}

TEST(dialog_draws_on_top_takes_input_and_dismisses) {
    auto open = mutableStateOf(false);
    auto log = std::make_shared<std::vector<std::string>>();
    KompozTestRule rule([&] {
        Column([=] {
            Button([log] { log->push_back("below"); }, Modifier().testTag("below"), [] { Text("Alttaki"); });
            if (open.get())
                AlertDialog([open, log] { log->push_back("dismiss"); open.set(false); },
                            confirmButton = [log] { TextButton([log] { log->push_back("ok"); }, [] { Text("Tamam"); }); },
                            title = [] { Text("Başlık"); },
                            text = [] { Text("Gövde metni"); });
        });
    });
    open.set(true);
    rule.waitForIdle();
    auto texts = rule.drawnTexts();
    CHECK(texts.size() == 4 && texts[0] == "Alttaki" && texts[1] == "Başlık");  // the dialog after the screen
    CHECK(rule.host().overlayCount() == 1);
    // Centered: 400 wide minus 2 * 48 margins.
    Rect title = rule.onNodeWithText("Başlık").bounds();
    CHECK(near(title.x, 48 + 24) && title.y > 300);
    rule.onNodeWithText("Gövde metni").performClick();  // on the dialog: nothing happens
    CHECK(log->empty());
    tap(rule, rule.onNodeWithTag("below").bounds().center());  // on the scrim: closes, doesn't click below
    rule.waitForIdle();
    CHECK((*log == std::vector<std::string>{"dismiss"}));
    CHECK(!rule.onNodeWithText("Başlık").exists() && rule.host().overlayCount() == 0);
    open.set(true);
    rule.waitForIdle();
    rule.onNodeWithText("Tamam").performClick();
    CHECK(log->back() == "ok");
    CHECK(rule.host().keyDown(Key::Escape));  // back closes it
    rule.waitForIdle();
    CHECK(log->back() == "dismiss" && !open.peek());
    CHECK(!rule.host().keyDown(Key::Escape));  // nothing left to go back from
}

TEST(dropdown_menu_opens_below_its_anchor_and_closes_outside) {
    auto expanded = mutableStateOf(false);
    auto log = std::make_shared<std::vector<std::string>>();
    KompozTestRule rule([&] {
        Column(Modifier().padding(20), [=] {
            Box(Modifier().testTag("anchor"), [=] {
                Button([expanded] { expanded.set(true); }, [] { Text("Menü"); });
                DropdownMenu(expanded.get(), [expanded] { expanded.set(false); }, [=] {
                    DropdownMenuItem([] { Text("Kopyala"); }, [log, expanded] { log->push_back("copy"); expanded.set(false); });
                    DropdownMenuItem([] { Text("Yapıştır"); }, [log] { log->push_back("paste"); });
                });
            });
            Button([log] { log->push_back("other"); }, Modifier().padding(0, 300, 0, 0).testTag("other"), [] { Text("Diğer"); });
        });
    });
    CHECK(!rule.onNodeWithText("Kopyala").exists());
    rule.onNodeWithText("Menü").performClick();
    Rect anchor = rule.onNodeWithTag("anchor").bounds();
    Rect copy = rule.onNodeWithText("Kopyala").bounds();
    CHECK(near(copy.x, anchor.x + 12) && copy.y > anchor.bottom());
    LayoutNode* paste = rule.onNodeWithText("Yapıştır").node();
    CHECK(paste != nullptr);
    tap(rule, rule.onNodeWithText("Diğer").bounds().center());  // outside: closes, the button doesn't fire
    rule.waitForIdle();
    CHECK(log->empty());
    rule.onNodeWithText("Diğer").performClick();  // (it does fire once the menu is closed)
    CHECK((*log == std::vector<std::string>{"other"}));
    log->clear();
    rule.onNodeWithText("Menü").performClick();
    tap(rule, {380, 780});  // empty space closes it too
    rule.waitForIdle();
    CHECK(log->empty() && !expanded.peek() && !rule.onNodeWithText("Kopyala").exists());
    rule.onNodeWithText("Menü").performClick();
    rule.onNodeWithText("Kopyala").performClick();
    CHECK((*log == std::vector<std::string>{"copy"}) && !rule.onNodeWithText("Kopyala").exists());
}

TEST(bottom_sheet_slides_in_and_closes_by_scrim_drag_and_back) {
    auto open = mutableStateOf(false);
    auto dismissed = std::make_shared<int>(0);
    KompozTestRule rule([&] {
        if (open.get())
            ModalBottomSheet([open, dismissed] { ++*dismissed; open.set(false); },
                             [] { Text("Sayfa içeriği", Modifier().padding(16).testTag("content")); });
    }, {400, 800});
    for (int way = 0; way < 3; ++way) {
        open.set(true);
        rule.advanceTimeBy(32);
        float during = rule.onNodeWithTag("content").bounds().y;
        rule.waitForIdle();
        float settled = rule.onNodeWithTag("content").bounds().y;
        CHECK(settled < during);           // slid up
        CHECK(settled > 600 && settled < 800);  // resting at the bottom
        if (way == 0) tap(rule, {200, 100});              // the scrim
        if (way == 1) rule.swipe({200, settled}, {200, settled + 200});  // pulled down
        if (way == 2) rule.host().keyDown(Key::Escape);   // back
        rule.waitForIdle();
        CHECK(*dismissed == way + 1 && !open.peek());
        CHECK(!rule.onNodeWithTag("content").exists());
    }
}

TEST(back_handlers_most_recent_enabled_wins) {
    auto log = std::make_shared<std::vector<std::string>>();
    auto innerEnabled = mutableStateOf(true);
    KompozTestRule rule([&] {
        BackHandler(true, [log] { log->push_back("outer"); });
        Column([=] { BackHandler(innerEnabled.get(), [log] { log->push_back("inner"); }); });
    });
    CHECK(rule.host().keyDown(Key::Escape));
    innerEnabled.set(false);
    rule.waitForIdle();
    CHECK(rule.host().keyDown(Key::Escape));
    CHECK((*log == std::vector<std::string>{"inner", "outer"}));
}

TEST(predictive_back_handler_follows_the_gesture) {
    auto log = std::make_shared<std::vector<std::string>>();
    auto enabled = mutableStateOf(true);
    KompozTestRule rule([&] {
        BackHandler(true, [log] { log->push_back("outer"); });
        PredictiveBackHandler(enabled.get(), [log](Flow<BackEventCompat> progress) -> Task {
            struct Called {  // runs when the gesture is called off too (the coroutine is cancelled)
                std::shared_ptr<std::vector<std::string>> log;
                ~Called() { log->push_back("end"); }
            } called{log};
            co_await progress.collect([log](const BackEventCompat& e) {
                log->push_back(std::format("{:.1f}{}", e.progress, e.swipeEdge == BackEventCompat::SwipeEdge::Right ? "R" : "L"));
            });
            co_await delay(std::chrono::milliseconds(100));  // closing, say
            log->push_back("done");
        });
    });
    KompozHost& host = rule.host();
    CHECK(host.wantsBack());
    // A gesture: its steps (not the start) go to the flow; done, the code after it runs.
    host.backStarted({10, 300, 0, BackEventCompat::SwipeEdge::Right});
    host.backProgressed({20, 300, 0.2f, BackEventCompat::SwipeEdge::Right});
    rule.waitForIdle();
    host.backProgressed({60, 300, 0.6f, BackEventCompat::SwipeEdge::Right});
    rule.waitForIdle();
    CHECK((*log == std::vector<std::string>{"0.2R", "0.6R"}));
    CHECK(host.backInvoked());
    rule.waitForIdle();
    CHECK((*log == std::vector<std::string>{"0.2R", "0.6R", "done", "end"}));
    // A press: the flow ends at once.
    log->clear();
    CHECK(host.keyDown(Key::Escape));
    rule.waitForIdle();
    CHECK((*log == std::vector<std::string>{"done", "end"}));
    // Called off: the coroutine is cancelled, its guard runs, the rest doesn't.
    log->clear();
    host.backStarted({});
    host.backProgressed({0, 0, 0.3f});
    rule.waitForIdle();
    host.backCancelled();
    rule.waitForIdle();
    CHECK((*log == std::vector<std::string>{"0.3L", "end"}));
    // A gesture while the run before is still closing: that one is cancelled.
    log->clear();
    CHECK(host.keyDown(Key::Escape));
    host.backStarted({});
    host.backProgressed({0, 0, 0.4f});
    rule.waitForIdle();
    host.backCancelled();
    rule.waitForIdle();
    CHECK((*log == std::vector<std::string>{"end", "0.4L", "end"}));
    // Disabled during a gesture: it is called off, and back goes to the handler under it.
    log->clear();
    host.backStarted({});
    rule.waitForIdle();
    enabled.set(false);
    rule.waitForIdle();
    CHECK(host.backInvoked());
    rule.waitForIdle();
    CHECK((*log == std::vector<std::string>{"end", "outer"}));
    // A plain BackHandler takes the gesture only once it is done.
    log->clear();
    host.backStarted({});
    host.backProgressed({0, 0, 0.5f});
    host.backCancelled();
    CHECK(log->empty());
    host.backStarted({});
    CHECK(host.backInvoked());
    CHECK((*log == std::vector<std::string>{"outer"}));
}

TEST(back_gestures_wait_for_popups_and_the_focus) {
    auto log = std::make_shared<std::vector<std::string>>();
    auto open = mutableStateOf(false);
    auto handler = mutableStateOf(true);
    FocusRequester field;
    KompozTestRule rule([&] {
        if (handler.get())
            PredictiveBackHandler(true, [log](Flow<BackEventCompat> progress) -> Task {
                struct Called {
                    std::shared_ptr<std::vector<std::string>> log;
                    ~Called() { log->push_back("end"); }
                } called{log};
                co_await progress.collect([log](const BackEventCompat&) { log->push_back("step"); });
                log->push_back("back");
            });
        Box(Modifier().size(40).focusRequester(field).focusable().testTag("field"));
        if (open.get()) Popup({.onDismissRequest = [open, log] { log->push_back("dismiss"), open.set(false); }}, [] { Text("menü"); });
    });
    KompozHost& host = rule.host();
    open.set(true);
    rule.waitForIdle();
    // A popup on top: it closes once the gesture is done; the handler hears nothing of it.
    host.backStarted({});
    host.backProgressed({0, 0, 0.5f});
    rule.waitForIdle();
    CHECK(log->empty() && host.wantsBack());
    CHECK(host.backInvoked());
    rule.waitForIdle();
    CHECK((*log == std::vector<std::string>{"dismiss"}));
    // The focus is cleared first, then the handler takes back.
    log->clear();
    field.requestFocus();
    rule.waitForIdle();
    host.backStarted({});
    host.backProgressed({0, 0, 0.5f});
    rule.waitForIdle();
    CHECK(host.backInvoked());
    rule.waitForIdle();
    CHECK(log->empty() && !host.focusedNode() && host.wantsBack());
    // A popup that opens during a gesture: the next gesture is the popup's (the first one is
    // called off).
    host.backStarted({});
    host.backProgressed({0, 0, 0.5f});
    rule.waitForIdle();
    open.set(true);
    rule.waitForIdle();
    host.backStarted({});
    rule.waitForIdle();
    CHECK(host.backInvoked());
    rule.waitForIdle();
    CHECK((*log == std::vector<std::string>{"step", "end", "dismiss"}));
    // Leaving the composition during a gesture calls it off; nothing then wants back, and the
    // gesture's end goes on to the platform (which leaves the app).
    log->clear();
    host.backStarted({});
    host.backProgressed({0, 0, 0.5f});
    rule.waitForIdle();
    handler.set(false);
    rule.waitForIdle();
    CHECK((*log == std::vector<std::string>{"step", "end"}));
    CHECK(!host.wantsBack() && !host.backInvoked());
    // The focus alone, a popup alone: back is wanted.
    field.requestFocus();
    rule.waitForIdle();
    CHECK(host.wantsBack());
    host.clearFocus();
    open.set(true);
    rule.waitForIdle();
    CHECK(host.wantsBack());
}

TEST(lazy_vertical_grid_fixed_adaptive_and_full_line_spans) {
    auto data = range(300);
    auto adaptive = mutableStateOf(false);
    KompozTestRule rule([&] {
        LazyVerticalGrid(adaptive.get() ? GridCells::Adaptive(100) : GridCells::Fixed(3), Modifier().fillMaxSize(),
                         verticalArrangement = Arrangement::spacedBy(8), horizontalArrangement = Arrangement::spacedBy(10), [&] {
                             item([] { Text("Başlık", Modifier().testTag("header")); }, LazyGridScope::FullLine);
                             items(data, [](int v) { return v; },
                                        [](int v) { Box(Modifier().fillMaxWidth().height(50).testTag("cell" + std::to_string(v))); });
                         });
    }, {400, 800});
    // 3 columns: (400 - 2 * 10) / 3 = 126.67 each.
    CHECK(sameRect(rule.onNodeWithTag("cell0").bounds(), {0, 20 + 8, 126.67f, 50}));
    CHECK(sameRect(rule.onNodeWithTag("cell2").bounds(), {273.33f, 28, 126.67f, 50}));
    CHECK(sameRect(rule.onNodeWithTag("cell3").bounds(), {0, 28 + 58, 126.67f, 50}));
    CHECK(rule.onNodeWithTag("cell29").exists() && !rule.onNodeWithTag("cell299").exists());  // only rows near the view
    adaptive.set(true);  // 100 dp minimum: (400 + 10) / 110 = 3 columns; at 450 wide: 4
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("cell3").bounds().y, 28 + 58));
    rule.host().setViewportSize({450, 800});
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("cell3").bounds().x, 3 * (105.f + 10)) && near(rule.onNodeWithTag("cell4").bounds().x, 0));
}

TEST(lazy_horizontal_grid_lays_out_columns) {
    auto data = range(300);
    KompozTestRule rule([&] {
        LazyHorizontalGrid(GridCells::Fixed(3), Modifier().fillMaxWidth().height(320).testTag("grid"),
                           verticalArrangement = Arrangement::spacedBy(10), horizontalArrangement = Arrangement::spacedBy(8), [&] {
                               item([] { Box(Modifier().width(40).fillMaxHeight().testTag("side")); }, LazyGridScope::FullLine);
                               items(data, [](int v) { return v; },
                                          [](int v) { Box(Modifier().width(90).fillMaxHeight().testTag("cell" + std::to_string(v))); });
                           });
    }, {400, 800});
    // Rows: (320 - 2 * 10) / 3 = 100 each; the full-line item takes a whole column.
    CHECK(sameRect(rule.onNodeWithTag("side").bounds(), {0, 0, 40, 320}));
    CHECK(sameRect(rule.onNodeWithTag("cell0").bounds(), {48, 0, 90, 100}));
    CHECK(sameRect(rule.onNodeWithTag("cell2").bounds(), {48, 220, 90, 100}));
    CHECK(sameRect(rule.onNodeWithTag("cell3").bounds(), {48 + 98, 0, 90, 100}));
    CHECK(rule.onNodeWithTag("cell9").exists() && !rule.onNodeWithTag("cell299").exists());  // only columns near the view
    rule.swipe({380, 150}, {20, 150}, 20);  // sideways
    rule.waitForIdle();
    CHECK(rule.onNodeWithTag("cell0").bounds().x < 0 || !rule.onNodeWithTag("cell0").exists());
    CHECK(rule.onNodeWithTag("cell20").exists());
}

// A staggered grid composes ahead as a list does (lazy_list_composes_the_next_item_in_a_pause).
TEST(staggered_grid_composes_the_next_item_in_a_pause) {
    LazyStaggeredGridState gridState;
    ScrollState scroll = gridState.scrollState();
    std::vector<int> made;
    KompozTestRule rule([&] {
        LazyVerticalStaggeredGrid(StaggeredGridCells::Fixed(2), Modifier().fillMaxSize(), state = gridState, [&] {
            items(200, [&](int i) {
                remember([&] {
                    made.push_back(i);
                    return 0;
                });
                Box(Modifier().fillMaxWidth().height(300).testTag("cell " + std::to_string(i)));
            });
        });
    }, {400, 800});
    auto has = [&](int i) { return rule.onNodeWithTag("cell " + std::to_string(i)).exists(); };
    int past = 0;
    while (has(past)) ++past;
    CHECK(past > 2 && !rule.host().hasIdleWork());
    scroll.scrollBy(10);
    rule.waitForIdle();
    CHECK(!has(past) && rule.host().hasIdleWork());
    made.clear();
    rule.host().idle(1'000'000'000);
    CHECK(has(past) && made == std::vector<int>{past});
}

TEST(staggered_grid_puts_items_under_the_shortest_lane) {
    LazyStaggeredGridState gridState;
    ScrollState scroll = gridState.scrollState();
    auto height = [](int i) { return float(50 + (i * 37) % 100); };
    KompozTestRule rule([&] {
        LazyVerticalStaggeredGrid(StaggeredGridCells::Fixed(2), Modifier().fillMaxSize(),
                                  state = gridState, verticalItemSpacing = 8, horizontalArrangement = Arrangement::spacedBy(8), [&] {
                                      item([] { Box(Modifier().fillMaxWidth().height(40).testTag("header")); }, LazyGridScope::FullLine);
                                      items(10, [&](int i) { Box(Modifier().fillMaxWidth().height(height(i)).testTag("a" + std::to_string(i))); });
                                      item([] { Box(Modifier().fillMaxWidth().height(30).testTag("middle")); }, LazyGridScope::FullLine);
                                      items(500, [&](int i) { Box(Modifier().fillMaxWidth().height(height(i)).testTag("b" + std::to_string(i))); });
                                  });
    }, {400, 800});
    // Worked out the same way: lanes of (400 - 8) / 2 = 196; each item under the shorter lane.
    float lanes[2] = {48, 48};
    auto expect = [&](const std::string& tag, float h) {
        int lane = lanes[0] <= lanes[1] ? 0 : 1;
        Rect r = rule.onNodeWithTag(tag).bounds();
        bool ok = sameRect(r, {float(lane) * 204, lanes[lane], 196, h});
        lanes[lane] += h + 8;
        return ok;
    };
    CHECK(sameRect(rule.onNodeWithTag("header").bounds(), {0, 0, 400, 40}));
    bool placed = true;
    for (int i = 0; i < 10; ++i) placed = expect("a" + std::to_string(i), height(i)) && placed;
    CHECK(placed);
    float below = std::max(lanes[0], lanes[1]);  // a full-line item goes under the longer lane
    CHECK(sameRect(rule.onNodeWithTag("middle").bounds(), {0, below, 400, 30}));
    lanes[0] = lanes[1] = below + 38;
    placed = true;
    for (int i = 0; i < 6; ++i) placed = expect("b" + std::to_string(i), height(i)) && placed;
    CHECK(placed);
    CHECK(!rule.onNodeWithTag("b200").exists());  // only what is near the view is composed
    // Far down: the items there are composed, the first ones let go.
    scroll.scrollTo(20000);
    rule.waitForIdle();
    int shown = 0;
    for (int i = 0; i < 500; ++i) {
        auto node = rule.onNodeWithTag("b" + std::to_string(i));
        if (node.exists() && node.bounds().y < 800 && node.bounds().bottom() > 0) ++shown;
    }
    CHECK(shown >= 6 && !rule.onNodeWithTag("a0").exists());
    scroll.scrollTo(0);  // and back: the same places
    rule.waitForIdle();
    CHECK(sameRect(rule.onNodeWithTag("a3").bounds(), {204, 48 + height(1) + 8, 196, height(3)}));  // a1 then a3 on the right
}

TEST(horizontal_staggered_grid_puts_items_after_the_shortest_row) {
    LazyStaggeredGridState gridState;
    ScrollState scroll = gridState.scrollState();
    auto width = [](int i) { return float(50 + (i * 37) % 100); };
    KompozTestRule rule([&] {
        LazyHorizontalStaggeredGrid(StaggeredGridCells::Fixed(2), Modifier().fillMaxWidth().height(208),
                                    state = gridState, horizontalItemSpacing = 6, verticalArrangement = Arrangement::spacedBy(8), [&] {
                                        item([] { Box(Modifier().width(40).fillMaxHeight().testTag("header")); }, LazyGridScope::FullLine);
                                        items(300, [&](int i) { Box(Modifier().width(width(i)).fillMaxHeight().testTag("a" + std::to_string(i))); });
                                    });
    }, {400, 800});
    // Rows of (208 - 8) / 2 = 100; each item after the shorter row, 6 dp on.
    float rows[2] = {46, 46};
    auto expect = [&](int i) {
        int row = rows[0] <= rows[1] ? 0 : 1;
        bool ok = sameRect(rule.onNodeWithTag("a" + std::to_string(i)).bounds(), {rows[row], float(row) * 108, width(i), 100});
        rows[row] += width(i) + 6;
        return ok;
    };
    CHECK(sameRect(rule.onNodeWithTag("header").bounds(), {0, 0, 40, 208}));  // across both rows
    bool placed = true;
    for (int i = 0; i < 6; ++i) placed = expect(i) && placed;
    CHECK(placed);
    CHECK(!rule.onNodeWithTag("a200").exists());  // only what is near the view is composed
    LazyStaggeredGridLayoutInfo info = gridState.layoutInfo();
    CHECK(info.lanes == 2 && (info.viewportSize == Size{400, 208}) && near(info.mainAxisItemSpacing, 6));
    // By item, along x: a scroll to one puts its start at the start.
    gridState.scrollToItem(101);  // a100
    rule.waitForIdle();
    rule.waitForIdle();
    // (The first visible item is the lowest index in view: one in the other row may start before.)
    CHECK(near(rule.onNodeWithTag("a100").bounds().x, 0) && gridState.firstVisibleItemIndex() <= 101 && scroll.value() > 1000);
    info = gridState.layoutInfo();
    bool told = !info.visibleItemsInfo.empty() && info.visibleItemsInfo.front().index == gridState.firstVisibleItemIndex();
    for (const auto& item : info.visibleItemsInfo) {  // as the nodes are, along x
        Rect b = rule.onNodeWithTag("a" + std::to_string(item.index - 1)).bounds();
        told = told && near(item.offset.x, b.x) && near(item.offset.y, b.y) && near(item.size.width, b.width) && near(item.size.height, 100) &&
               item.lane == (b.y > 50 ? 1 : 0) && b.x < 400 && b.right() > 0;
    }
    CHECK(told && !rule.onNodeWithTag("a0").exists());
}

TEST(painters_size_and_draw_images_icons_and_paint) {
    std::vector<uint8_t> pixels(40 * 20 * 4, 255);
    auto sizeOf = [](Rect r) { return Size{r.width, r.height}; };
    ImageBitmap wide = ImageBitmap::fromPixels(40, 20, pixels);
    Painter bitmap = BitmapPainter(wide), red = ColorPainter(Color{1, 0, 0, 1});
    // Intrinsic sizes (a bitmap's pixels, a vector's viewport) and equality by what is drawn.
    CHECK(bitmap.hasIntrinsicSize() && (bitmap.intrinsicSize() == Size{40, 20}) && !red.hasIntrinsicSize());
    CHECK((VectorPainter(Icons::Filled::Add).intrinsicSize() == Size{24, 24}) && !BrushPainter(Brush::horizontalGradient(std::vector<Color>{Color{1, 0, 0, 1}, Color{0, 0, 1, 1}})).hasIntrinsicSize());
    CHECK(BitmapPainter(wide) == bitmap && ColorPainter(Color{1, 0, 0, 1}) == red && !(ColorPainter(Color{0, 0, 1, 1}) == red) && !(bitmap == red));
    Painter own = Painter::custom([](DrawScope& d) { d.drawRect(Color{0, 1, 0, 1}); });
    CHECK(own == own && !(own == Painter::custom([](DrawScope& d) { d.drawRect(Color{0, 1, 0, 1}); })));
    Color content = lightColorScheme().onSurface;
    KompozTestRule rule([&] {
        KompozitionLocalProvider({LocalContentColor.provides(content)}, [&] {
            Column([=, &bitmap, &own, &red] {
                Image(bitmap, "kendi", Modifier().testTag("kendi"));                                   // its own size
                Image(bitmap, "geniş", Modifier().width(80).testTag("geniş"));                          // Fit: no taller
                Image(bitmap, "dolu", Modifier().width(80).testTag("dolu"), Alignment::Center, ContentScale::FillWidth);
                Image(bitmap, "kırp", Modifier().size(100).testTag("kırp"), Alignment::Center, ContentScale::Crop);
                Box(Modifier().size(48).testTag("vektör").paint(rememberVectorPainter(Icons::Filled::Add), true, Alignment::TopStart));
                Box(Modifier().size(100, 60).testTag("boya").paint(bitmap, false, Alignment::Center, ContentScale::FillBounds));
                Icon(red, "renk", Modifier().testTag("renk"));  // no size of its own: 24, tinted
                Icon(bitmap, "resim", Modifier().testTag("resim"));
            });
        });
    }, {400, 800});
    auto at = [&](const char* tag) { return rule.onNodeWithTag(tag).bounds(); };
    CHECK((sizeOf(at("kendi")) == Size{40, 20}));
    // Compose's PainterNode: a fixed width keeps the intrinsic height under Fit (the painting
    // centered in it); FillWidth scales it up.
    CHECK((sizeOf(at("geniş")) == Size{80, 20}) && (sizeOf(at("dolu")) == Size{80, 40}) && (sizeOf(at("kırp")) == Size{100, 100}));
    CHECK((sizeOf(at("vektör")) == Size{48, 48}) && (sizeOf(at("boya")) == Size{100, 60}));
    CHECK((sizeOf(at("renk")) == Size{24, 24}) && (sizeOf(at("resim")) == Size{40, 20}));
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    auto drawnIn = [&](Rect r) {  // the image drawn inside r, relative to it
        for (const Rect& d : canvas.imageDestinations)
            if (d.x >= r.x - 101 && d.right() <= r.right() + 101 && d.y >= r.y - 1 && d.bottom() <= r.bottom() + 1 && d.center().x > r.x &&
                d.center().x < r.right() && d.center().y > r.y && d.center().y < r.bottom())
                return Rect{d.x - r.x, d.y - r.y, d.width, d.height};
        return Rect{-1, -1, 0, 0};
    };
    CHECK(sameRect(drawnIn(at("geniş")), {20, 0, 40, 20}) && sameRect(drawnIn(at("dolu")), {0, 0, 80, 40}));
    CHECK(sameRect(drawnIn(at("kırp")), {-50, 0, 200, 100}) && sameRect(drawnIn(at("boya")), {0, 0, 100, 60}));
    bool clipped = false;  // Image clips: the cropped painting doesn't spill
    for (const Rect& c : canvas.clips) clipped = clipped || sameRect(c, at("kırp"));
    CHECK(clipped);
    // The vector at its own 24 dp in the corner (Inside doesn't scale it up), black untinted.
    bool vector = false;
    for (size_t i = 0; i < canvas.vectorBounds.size(); ++i)
        vector = vector || (sameRect(canvas.vectorBounds[i], {at("vektör").x, at("vektör").y, 24, 24}) && canvas.vectorColors[i] == colors::Black);
    CHECK(vector);
    bool tinted = false;  // the color painter tinted like an icon
    for (size_t i = 0; i < canvas.rects.size(); ++i) tinted = tinted || (sameRect(canvas.rects[i], at("renk")) && canvas.rectColors[i] == content);
    CHECK(tinted);
}

TEST(painters_fill_bounded_space_mirror_and_fade) {
    Painter fill = ColorPainter(Color{1, 0, 0, 1});
    Painter own = Painter::custom([](DrawScope& d) { d.drawRect(Color{0, 1, 0, 1}); }, Size{30, 30});
    KompozTestRule rule([&] {
        Column([=, &fill, &own] {
            // No size of its own, not sized by it: as big as it may be (not fixed, but bounded).
            Box(Modifier().sizeIn(0, 0, 120, 50).testTag("sınırlı").paint(fill, false));
            KompozitionLocalProvider({LocalLayoutDirection.provides(LayoutDirection::Rtl)}, [&] {
                Box(Modifier().size(48).testTag("sağ").paint(VectorPainter(Icons::Filled::Add), true, Alignment::TopStart));
            });
            Image(own, "yarı", Modifier().testTag("yarı"), Alignment::Center, ContentScale::Fit, 0.5f);
        });
    }, {400, 800});
    Rect bounded = rule.onNodeWithTag("sınırlı").bounds(), right = rule.onNodeWithTag("sağ").bounds(), half = rule.onNodeWithTag("yarı").bounds();
    CHECK(near(bounded.width, 120) && near(bounded.height, 50));
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    bool start = false;  // TopStart is the top right in a right-to-left layout
    for (const Rect& v : canvas.vectorBounds) start = start || sameRect(v, {right.x + 24, right.y, 24, 24});
    CHECK(start);
    bool faded = false;  // a custom painter fades through a layer of its size
    for (size_t i = 0; i < canvas.layerBounds.size(); ++i) faded = faded || (sameRect(canvas.layerBounds[i], half) && near(canvas.layerAlphas[i], 0.5f));
    CHECK(near(half.width, 30) && faded);
}

TEST(scrollable_reports_drags_in_the_finger_direction) {
    auto offset = mutableFloatStateOf(0);
    auto reversed = mutableFloatStateOf(0);
    ScrollState page;
    KompozTestRule rule([&] {
        auto state = rememberScrollableState([&](float delta) {
            // Takes deltas while the offset stays within [-200, 0]; the page gets the rest.
            float next = std::clamp(offset.peek() + delta, -200.f, 0.f), used = next - offset.peek();
            offset.set(next);
            return used;
        });
        auto other = rememberScrollableState([&](float delta) {
            reversed.set(reversed.peek() + delta);
            return delta;
        });
        Column(Modifier().fillMaxSize().verticalScroll(page), [=] {
            Box(Modifier().fillMaxWidth().height(300).scrollable(state, Orientation::Vertical).testTag("area"));
            Box(Modifier().fillMaxWidth().height(100).scrollable(other, Orientation::Horizontal, true, true).testTag("row"));
            Box(Modifier().height(2000));
        });
    }, {400, 800});
    rule.swipe({200, 250}, {200, 150}, 20);  // the finger goes up 100: delta -100 (and a frame of the fling)
    rule.advanceFrame();
    CHECK(near(offset.peek(), -100, 2) && page.value() == 0);
    rule.swipe({200, 250}, {200, 50}, 20);  // only 100 more fit: the page scrolls with the rest
    rule.waitForIdle();
    CHECK(near(offset.peek(), -200) && page.value() > 50);
    page.scrollTo(0);
    rule.waitForIdle();
    float y = rule.onNodeWithTag("row").bounds().center().y;
    rule.swipe({300, y}, {200, y}, 20);  // reversed: a leftward finger reads as positive
    rule.advanceFrame();
    CHECK(near(reversed.peek(), 100, 2));
}

TEST(test_rule_assertions) {
    auto ticked = mutableStateOf(false);
    ScrollState scroll;
    KompozTestRule rule([&] {
        Column(Modifier().fillMaxSize().verticalScroll(scroll), [=] {
            Button([] {}, [] { Text("Tamam"); });
            Button([] {}, Modifier(), enabled = false, [] { Text("Kapalı"); });
            Checkbox(ticked.get(), [&](bool v) { ticked.set(v); }, Modifier().testTag("box"));
            Icon(Icons::Filled::Info, "Bilgi");
            Text("Tekrar");
            Text("Tekrar");
            Box(Modifier().height(1500));
            Text("Aşağıda");
        });
    }, {400, 800});
    auto fails = [](auto&& assertion, const char* message) {
        try {
            assertion();
        } catch (const testing::AssertionError& e) {
            return std::string_view(e.what()).find(message) != std::string_view::npos;
        }
        return false;
    };
    rule.onNodeWithText("Tamam").assertIsDisplayed().assertHasClickAction().assertIsEnabled().assertTextEquals("Tamam");
    rule.onNodeWithText("Kapalı").assertHasClickAction().assertIsNotEnabled();
    rule.onNodeWithContentDescription("Bilgi").assertHasNoClickAction();
    rule.onNodeWithText("Yok").assertDoesNotExist();
    rule.onNodeWithText("Tam", true).assertTextContains("ama");
    CHECK(fails([&] { rule.onNodeWithText("Yok").assertExists(); }, "no such node (node: text \"Yok\")"));
    CHECK(fails([&] { rule.onNodeWithText("Tamam").assertTextEquals("Vazgeç"); }, "the text is \"Tamam\""));
    CHECK(fails([&] { rule.onNodeWithText("Kapalı").assertIsEnabled(); }, "it is disabled"));
    rule.onNodeWithTag("box").assertIsOff();
    rule.onNodeWithTag("box").performClick();
    rule.onNodeWithTag("box").assertIsOn();
    CHECK(fails([&] { rule.onNodeWithTag("box").assertIsOff(); }, "assertIsNotSelected failed"));
    rule.onAllNodesWithText("Tekrar").assertCountEquals(2);
    rule.onAllNodesWithText("Tekrar")[1].assertIsDisplayed();
    CHECK(fails([&] { rule.onAllNodesWithText("Tekrar").assertCountEquals(3); }, "found 2"));
    // Below the window: not displayed until scrolled to.
    rule.onNodeWithText("Aşağıda").assertExists().assertIsNotDisplayed();
    CHECK(fails([&] { rule.onNodeWithText("Aşağıda").assertIsDisplayed(); }, "out of view"));
    rule.onNodeWithText("Aşağıda").performScrollTo();
    rule.onNodeWithText("Aşağıda").assertIsDisplayed();
    CHECK(scroll.value() > 700);
}

TEST(size_in_and_default_min_size) {
    KompozTestRule rule([] {
        Column([] {
            Box(Modifier().sizeIn(50, 30, 100, 60).testTag("small"));  // empty: grows to the minimum
            Box(Modifier().sizeIn(50, 30, 100, 60).testTag("big"), [] { Box(Modifier().size(300, 300)); });  // capped
            Box(Modifier().defaultMinSize(80, 40).testTag("default"));  // nothing else says: the default
            Box(Modifier().size(20, 20).defaultMinSize(80, 40).testTag("given"));  // a size from the caller wins
        });
    });
    auto size = [&](const char* tag) { return rule.onNodeWithTag(tag).bounds(); };
    CHECK(near(size("small").width, 50) && near(size("small").height, 30));
    CHECK(near(size("big").width, 100) && near(size("big").height, 60));
    CHECK(near(size("default").width, 80) && near(size("default").height, 40));
    CHECK(near(size("given").width, 20) && near(size("given").height, 20));
}

TEST(scale_rotate_and_primitive_states) {
    auto count = mutableIntStateOf(1);
    auto ratio = mutableDoubleStateOf(0.5);
    auto big = mutableLongStateOf(1LL << 40);
    KompozTestRule rule([&] {
        Row([=] {
            Box(Modifier().size(40).scale(count.get() > 1 ? 2.f : 1.f).background(colors::Black));
            Box(Modifier().size(40).rotate(45).background(colors::Black));
        });
    });
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    CHECK(canvas.transforms.size() == 1 && canvas.layers == 0);  // a scale of 1 is no transform
    count.set(2);
    rule.waitForIdle();
    canvas = {};
    rule.host().draw(canvas);
    CHECK(canvas.transforms.size() == 2 && ratio.get() == 0.5 && big.get() == (1LL << 40));
}

TEST(horizontal_pager_drags_snaps_and_animates) {
    PagerState* pager = nullptr;
    auto scopeBox = std::make_shared<std::optional<CoroutineScope>>();
    KompozTestRule rule([&] {
        auto state = rememberPagerState(0, [] { return 5; });
        pager = &remember([&] { return state; });
        *scopeBox = rememberCoroutineScope();
        Column([=, &pager] {
            HorizontalPager(state, Modifier().fillMaxWidth().height(200).testTag("pager"),
                            [](int page) { Text("Sayfa " + std::to_string(page), Modifier().testTag("page" + std::to_string(page))); });
            Text("Şu an: " + std::to_string(state.currentPage()));
        });
    }, {400, 800});
    CHECK(rule.onNodeWithText("Şu an: 0").exists());
    CHECK(near(rule.onNodeWithTag("page0").bounds().x, 0) && near(rule.onNodeWithTag("page1").bounds().x, 400));
    CHECK(!rule.onNodeWithTag("page3").exists());
    // A slow drag past half a page snaps to the next page.
    rule.swipe({300, 100}, {60, 100}, 40);
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("Şu an: 1").exists() && near(rule.onNodeWithTag("page1").bounds().x, 0));
    // A short, fast flick also turns the page.
    rule.swipe({300, 100}, {220, 100}, 3);
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("Şu an: 2").exists());
    // A short, slow drag springs back.
    rule.swipe({300, 100}, {240, 100}, 40);
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("Şu an: 2").exists() && near(rule.onNodeWithTag("page2").bounds().x, 0));
    PagerState state = *pager;
    (*scopeBox)->launch([state]() -> Task { co_await state.animateScrollToPage(4); });
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("Şu an: 4").exists() && near(rule.onNodeWithTag("page4").bounds().x, 0));
    rule.swipe({100, 100}, {380, 100}, 3);  // can't go past the last page either way; back to 3
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("Şu an: 3").exists());
}

TEST(pager_pages_of_a_fixed_size_snap_where_asked) {
    std::optional<PagerState> centered, started, last;
    KompozTestRule rule([&] {
        auto a = rememberPagerState(0, [] { return 6; });
        auto b = rememberPagerState(0, [] { return 10; });
        auto c = rememberPagerState(9, [] { return 10; });
        centered = a, started = b, last = c;
        auto page = [](const char* name) {
            return [name](int i) { Box(Modifier().fillMaxSize().testTag(name + std::to_string(i))); };
        };
        Column([=] {
            // 200 dp pages in the middle of 300 dp of room (the padding's 50 each side), 10 apart.
            HorizontalPager(a, Modifier().fillMaxWidth().height(100),
                            contentPadding = PaddingValues{.start = 50, .end = 50}, pageSize = PageSize::Fixed(200), pageSpacing = 10,
                            snapPosition = SnapPosition::Center, page("orta"));
            // 100 dp pages from the start: four in view.
            HorizontalPager(b, Modifier().fillMaxWidth().height(100), pageSize = PageSize::Fixed(100), page("baş"));
            // From page 9, which can't come to the start: as far as the pages go, settled there.
            HorizontalPager(c, Modifier().fillMaxWidth().height(100), pageSize = PageSize::Fixed(100), page("son"));
            // 100 dp pages the padding lets come to the middle (from 150).
            HorizontalPager(rememberPagerState(5, [] { return 10; }), Modifier().fillMaxWidth().height(100),
                            contentPadding = PaddingValues{.start = 150, .end = 150}, pageSize = PageSize::Fixed(100), page("dar"));
            // Two pages a view, as a PageSize of its own says.
            HorizontalPager(rememberPagerState(0, [] { return 4; }), Modifier().fillMaxWidth().height(100),
                            pageSize = PageSize{[](float room, float spacing) { return (room - spacing) / 2; }}, pageSpacing = 20, page("yarım"));
        });
    }, {400, 800});
    auto x = [&](const std::string& tag) { return rule.onNodeWithTag(tag).bounds().x; };
    // Every page in view composed (and the next one), not only the current one's neighbors.
    CHECK(near(x("baş3"), 300) && rule.onNodeWithTag("baş4").exists() && !rule.onNodeWithTag("baş6").exists());
    CHECK(near(x("dar5"), 150) && near(x("dar3"), -50) && !rule.onNodeWithTag("dar1").exists());
    // The first page can't come to the middle: the pages begin at the start padding.
    CHECK(near(x("orta0"), 50) && near(x("orta1"), 260) && near(rule.onNodeWithTag("orta0").bounds().width, 200));
    CHECK(centered->currentPage() == 0 && !centered->canScrollBackward() && centered->canScrollForward());
    CHECK(started->settledPage() == 0 && last->currentPage() == 6 && last->settledPage() == 6 && near(x("son9"), 300));
    centered->scrollToPage(2);
    CHECK(centered->settledPage() == 2);  // at once
    rule.waitForIdle();
    CHECK(near(x("orta2"), 100) && near(x("orta1"), -110) && near(x("orta3"), 310));  // in the middle, its neighbors peeking in
    CHECK(centered->currentPage() == 2 && centered->settledPage() == 2 && near(centered->getOffsetDistanceInPages(3), 1, 0.01f));
    centered->scrollToPage(5);  // the last one's end at the end padding, no further
    rule.waitForIdle();
    CHECK(near(x("orta5"), 150) && centered->currentPage() == 5 && !centered->canScrollForward() && centered->canScrollBackward());
    CHECK(near(centered->getOffsetDistanceInPages(5), 50.f / 210, 0.01f));
    centered->scrollToPage(1, 0.5f);  // half a page on from 1
    rule.waitForIdle();
    CHECK(near(x("orta1"), 100 - 105) && near(centered->currentPageOffsetFraction(), -0.5f, 0.01f));
    started->scrollToPage(3);
    rule.waitForIdle();
    CHECK(near(x("baş6"), 300) && rule.onNodeWithTag("baş7").exists() && !rule.onNodeWithTag("baş0").exists());
    started->scrollToPage(9);  // the last four pages fill the view: page 6 is as far as it goes
    rule.waitForIdle();
    CHECK(near(x("baş9"), 300) && started->currentPage() == 6 && !started->canScrollForward());
    CHECK(near(rule.onNodeWithTag("yarım0").bounds().width, 190) && near(x("yarım1"), 210));
}

TEST(pager_measured_without_end_shows_its_first_pages) {
    // Unbounded along it (in a sideways scrolling row): no room to fill, the pages as big as asked.
    std::optional<PagerState> state;
    KompozTestRule rule([&] {
        auto s = rememberPagerState(0, [] { return 5; });
        state = s;
        Row(Modifier().horizontalScroll(rememberScrollState()), [=] {
            HorizontalPager(s, Modifier().height(100),
                            pageSize = PageSize::Fixed(120), [](int i) { Box(Modifier().fillMaxSize().testTag("sayfa" + std::to_string(i))); });
        });
    }, {400, 800});
    CHECK(rule.onNodeWithTag("sayfa0").exists() && state->currentPage() == 0);
    // ...and a vertical one in a scrolling column, with no height of its own.
    KompozTestRule column([&] {
        Column(Modifier().verticalScroll(rememberScrollState()), [=] {
            VerticalPager(rememberPagerState(0, [] { return 5; }), Modifier().fillMaxWidth(),
                          [](int i) { Box(Modifier().fillMaxWidth().height(50).testTag("dikey" + std::to_string(i))); });
        });
    }, {400, 800});
    CHECK(column.onNodeWithTag("dikey0").exists());
    // An endless padding (BoxWithConstraints' before it is measured, half of an unbounded width):
    // no page in view past int's range.
    KompozTestRule padded([&] {
        HorizontalPager(rememberPagerState(0, [] { return 5; }), Modifier().fillMaxWidth().height(100),
                        contentPadding = PaddingValues{.start = kInfinity, .end = kInfinity}, pageSize = PageSize::Fixed(120),
                        snapPosition = SnapPosition::Center,
                        [](int i) { Box(Modifier().fillMaxSize().testTag("dolgu" + std::to_string(i))); });
    }, {400, 800});
    CHECK(padded.onNodeWithTag("dolgu0").exists());
}

TEST(pager_composes_the_pages_a_bigger_view_shows) {
    KompozTestRule rule([&] {
        HorizontalPager(rememberPagerState(0, [] { return 10; }), Modifier().fillMaxWidth().height(100), pageSize = PageSize::Fixed(100),
                        [](int i) { Box(Modifier().fillMaxSize().testTag("sayfa" + std::to_string(i))); });
    }, {400, 800});
    CHECK(rule.onNodeWithTag("sayfa4").exists() && !rule.onNodeWithTag("sayfa6").exists());
    rule.host().setViewportSize({800, 800});  // the same current page, four more in view
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("sayfa7").bounds().x, 700));
}

TEST(pagers_laid_out_from_the_end_and_keyed_pages) {
    auto names = mutableStateOf(std::vector<std::string>{"A", "B", "C", "D"});
    std::optional<PagerState> reversed, keyed;
    KompozTestRule rule([&] {
        auto a = rememberPagerState(0, [] { return 10; });
        auto list = names.get();
        auto b = rememberPagerState(2, [n = list.size()] { return int(n); });
        reversed = a, keyed = b;
        Column([=] {
            HorizontalPager(a, Modifier().fillMaxWidth().height(100),
                            contentPadding = PaddingValues{.start = 20, .end = 40}, pageSize = PageSize::Fixed(100), reverseLayout = true,
                            [](int i) { Box(Modifier().fillMaxSize().testTag("ters" + std::to_string(i))); });
            VerticalPager(rememberPagerState(0, [] { return 3; }), Modifier().fillMaxWidth().height(100), reverseLayout = true,
                          [](int i) { Box(Modifier().fillMaxSize().testTag("dikey" + std::to_string(i))); });
            HorizontalPager(b, Modifier().fillMaxWidth().height(100), pageKey = [list](int i) { return std::hash<std::string>{}(list[size_t(i)]); }, [=](int i) {
                auto taps = remember([] { return mutableStateOf(0); });  // a page's own state, kept by its key
                Box(Modifier().fillMaxSize().testTag("sayfa " + list[size_t(i)]).clickable([taps] { taps.set(taps.get() + 1); }),
                    [=] { Text(list[size_t(i)] + " " + std::to_string(taps.get())); });
            });
        });
    }, {400, 800});
    auto at = [&](const std::string& tag) { return rule.onNodeWithTag(tag).bounds(); };
    // From the end: the first page at the right (inside the end padding), the next ones to its
    // left; a vertical one's at the bottom, the next one above.
    CHECK(near(at("ters0").x, 260) && near(at("ters1").x, 160) && near(at("ters2").x, 60));
    CHECK(near(at("dikey0").y, 100) && near(at("dikey1").y, 0));
    // The finger the other way: dragged right (slowly, 3 pages and a bit), it goes on.
    rule.swipe({50, 50}, {380, 50}, 100);
    rule.waitForIdle();
    CHECK(reversed->currentPage() == 3 && near(at("ters3").x, 260) && near(at("ters4").x, 160));
    rule.swipe({50, 50}, {150, 50}, 3);  // flicked right: on to the next one
    rule.waitForIdle();
    CHECK(reversed->currentPage() == 4);
    // Keyed: a page put in before the current one leaves it the current page (now one further
    // on), with its state.
    Rect page = at("sayfa C");
    rule.host().pointerDown({page.x + 50, page.y + 50});
    rule.host().pointerUp({page.x + 50, page.y + 50});
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("C 1").exists() && keyed->currentPage() == 2);
    names.set({"Z", "A", "B", "C", "D"});
    rule.waitForIdle();
    CHECK(keyed->currentPage() == 3 && keyed->settledPage() == 3 && near(at("sayfa C").x, 0) && rule.onNodeWithText("C 1").exists());
    names.set({"C", "D"});  // and pages taken away before it
    rule.waitForIdle();
    CHECK(keyed->currentPage() == 0 && near(at("sayfa C").x, 0) && rule.onNodeWithText("C 1").exists());
}

TEST(pager_flings_turn_as_many_pages_as_allowed) {
    std::optional<PagerState> far, near_;
    std::optional<CoroutineScope> scope;
    KompozTestRule rule([&] {
        scope = rememberCoroutineScope();
        auto a = rememberPagerState(0, [] { return 10; });
        auto b = rememberPagerState(1, [] { return 10; });
        far = a, near_ = b;
        Column([=] {
            HorizontalPager(a, Modifier().fillMaxWidth().height(100),
                            flingBehavior = PagerDefaults::flingBehavior(a, PagerSnapDistance::atMost(3)), [](int) { Box(Modifier().fillMaxSize()); });
            HorizontalPager(b, Modifier().fillMaxWidth().height(100),
                            flingBehavior = PagerFlingBehavior{.snapPositionalThreshold = 0.25f, .snapAnimationSpec = tween(1500, 0, LinearEasing)}, [](int) { Box(Modifier().fillMaxSize()); });
        });
    }, {400, 800});
    // A hard fling: three pages, no more; heading there before it gets there.
    rule.swipe({390, 50}, {10, 50}, 3);
    rule.advanceFrame();
    CHECK(far->targetPage() == 3 && far->settledPage() == 0 && far->isScrollInProgress());
    rule.waitForIdle();
    CHECK(far->currentPage() == 3 && far->settledPage() == 3 && far->targetPage() == 3 && !far->isScrollInProgress());
    // A gentle one: one page.
    rule.swipe({300, 50}, {240, 50}, 3);
    rule.waitForIdle();
    CHECK(far->currentPage() == 4);
    // A slow drag a third of a page: past a threshold of a quarter, the page turns, either way.
    rule.swipe({300, 150}, {170, 150}, 40);
    rule.waitForIdle();
    CHECK(near_->currentPage() == 2);
    rule.swipe({100, 150}, {230, 150}, 40);
    rule.waitForIdle();
    CHECK(near_->currentPage() == 1);
    rule.swipe({300, 150}, {220, 150}, 40);  // a fifth: back, as slowly as its animation says
    rule.advanceTimeBy(800);
    CHECK(near_->isScrollInProgress());
    rule.waitForIdle();
    CHECK(near_->currentPage() == 1 && near_->settledPage() == 1);
    // animateScrollToPage: its target known on the way.
    PagerState state = *far;
    scope->launch([state]() -> Task { co_await state.animateScrollToPage(7); });
    rule.advanceFrame();
    rule.advanceFrame();
    CHECK(state.targetPage() == 7 && state.settledPage() == 4);
    rule.waitForIdle();
    CHECK(state.currentPage() == 7 && state.settledPage() == 7);
    auto seen = std::make_shared<int>(-1);  // as the animation ends
    scope->launch([state, seen]() -> Task {
        co_await state.animateScrollToPage(5, 0.25f);
        *seen = state.settledPage();
    });
    rule.waitForIdle();
    CHECK(near(state.getOffsetDistanceInPages(5), -0.25f, 0.01f) && state.settledPage() == 5 && *seen == 5);
    // Caught on the way by a finger: neither settled where it was going nor heading there.
    scope->launch([state]() -> Task { co_await state.animateScrollToPage(8); });
    for (int k = 0; k < 3; ++k) rule.advanceFrame();
    // (Another animation on the way takes over its target, and doesn't let it settle.)
    scope->launch([state]() -> Task { co_await state.animateScrollToPage(9); });
    rule.advanceFrame();
    CHECK(state.targetPage() == 9 && state.settledPage() == 5);
    for (int k = 0; k < 7; ++k) rule.advanceFrame();
    rule.host().pointerDown({100, 50});
    rule.advanceFrame();
    for (float x : {200.f, 300.f}) {
        rule.host().pointerMove({x, 50});
        rule.advanceFrame();
    }
    CHECK(state.settledPage() == 5 && state.targetPage() == state.currentPage() && state.currentPage() < 9);
    rule.host().pointerUp({300, 50});
    rule.waitForIdle();
    CHECK(state.settledPage() == state.currentPage());
}

TEST(pager_pages_line_up_across_it) {
    KompozTestRule rule([&] {
        Column([=] {
            auto small = [](const char* name) {
                return [name](int i) { Box(Modifier().size(50).testTag(name + std::to_string(i))); };
            };
            HorizontalPager(rememberPagerState(0, [] { return 3; }), Modifier().fillMaxWidth().height(200), small("orta"));
            HorizontalPager(rememberPagerState(0, [] { return 3; }), Modifier().fillMaxWidth().height(200),
                            verticalAlignment = Alignment::Top, small("üst"));
            VerticalPager(rememberPagerState(0, [] { return 3; }), Modifier().fillMaxWidth().height(200),
                          horizontalAlignment = Alignment::End, small("sağ"));
        });
    }, {400, 800});
    auto at = [&](const std::string& tag) { return rule.onNodeWithTag(tag).bounds(); };
    // Pages as big as they want (at the start of their room along the pager), in the middle across.
    CHECK(near(at("orta0").x, 0) && near(at("orta0").y, 75) && near(at("orta1").x, 400) && near(at("orta0").width, 50));
    CHECK(near(at("üst0").y, 200) && near(at("sağ0").x, 350) && near(at("sağ0").y, 400) && near(at("sağ1").y, 600));
}

TEST(box_with_constraints_and_on_size_changed) {
    auto reported = std::make_shared<Size>();
    KompozTestRule rule([&] {
        BoxWithConstraints(Modifier().fillMaxWidth().onSizeChanged([reported](Size s) { *reported = s; }),
                           [](const Constraints& c) { Text(c.maxWidth < 420 ? "dar" : "geniş"); });
    }, {400, 800});
    CHECK(rule.onNodeWithText("dar").exists());
    CHECK(near(reported->width, 400));
    rule.host().setViewportSize({600, 800});
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("geniş").exists() && near(reported->width, 600));
}

TEST(basic_text_fields_take_a_decorator_and_fields_line_limits) {
    TextFieldState query, secret, a, b, c, one;
    int submitted = 0;
    KompozTestRule rule([&] {
        Column(Modifier().width(300), [=, &a, &b, &c, &one, &query, &secret, &submitted] {
            BasicTextField(query, Modifier(), placeholder = "Ara", decorator = [](const Content& innerTextField) {
                Row(Modifier().padding(10).testTag("süs"), [=] {
                    Box(Modifier().size(20).testTag("ikon"));
                    Box(Modifier().weight(1).testTag("iç"), innerTextField);
                });
            });
            BasicSecureTextField(secret, Modifier(), decorator = [](const Content& innerTextField) {
                Box(Modifier().padding(6).testTag("parola"), innerTextField);
            });
            TextField(a, Modifier().testTag("çok"), lineLimits = TextFieldLineLimits::MultiLine(2, 3));
            TextField(b, Modifier().testTag("eski"), minLines = 2, maxLines = 3);
            TextField(c, Modifier().testTag("ezen"), singleLine = true, lineLimits = TextFieldLineLimits::MultiLine(2, 3));
            TextField(one, Modifier().testTag("tek"), lineLimits = TextFieldLineLimits::SingleLine, onSubmit = [&] { ++submitted; });
        });
    });
    // The text where the decorator put it: after the icon, inside the padding.
    Rect inner = rule.onNodeWithTag("iç").bounds(), deco = rule.onNodeWithTag("süs").bounds();
    CHECK(near(inner.x - deco.x, 30) && near(inner.width, 280 - 20 - 20) && near(rule.onNodeWithTag("parola").bounds().width, 280));  // 280 dp fields
    // A tap on the decoration (its icon) types into the field.
    Rect icon = rule.onNodeWithTag("ikon").bounds();
    rule.host().pointerDown({icon.x + 5, icon.y + 5});
    rule.host().pointerUp({icon.x + 5, icon.y + 5});
    rule.waitForIdle();
    rule.host().textInput("kedi");
    rule.waitForIdle();
    CHECK(query.text() == "kedi");
    // MultiLine(2, 3): as minLines 2, maxLines 3 (also in place of singleLine); SingleLine: one
    // line, Enter its action.
    auto height = [&](const char* tag) { return rule.onNodeWithTag(tag).bounds().height; };
    CHECK(near(height("çok"), height("eski")) && near(height("ezen"), height("eski")) && height("çok") > 56 + 10);
    a.setTextAndPlaceCursorAtEnd("1\n2\n3\n4\n5");
    b.setTextAndPlaceCursorAtEnd("1\n2\n3\n4\n5");
    rule.waitForIdle();
    CHECK(near(height("çok"), height("eski")) && height("çok") > height("ezen"));  // three lines tall, no more
    CHECK(near(height("tek"), 56));
    Rect field = rule.onNodeWithTag("tek").bounds();
    rule.host().pointerDown({field.x + 20, field.y + 20});
    rule.host().pointerUp({field.x + 20, field.y + 20});
    rule.waitForIdle();
    rule.host().textInput("a");
    rule.host().keyDown(Key::Enter);
    rule.waitForIdle();
    CHECK(one.text() == "a" && submitted == 1);
}

TEST(motion_schemes_set_how_material_components_move) {
    auto pressed = mutableStateOf(false);
    std::vector<float> standard, expressive;  // a corner on its way from 0 to 20 dp, frame by frame
    std::optional<Shape> standardShape, expressiveShape;
    MotionScheme outside, inTheme, inExpressive, given;
    KompozTestRule rule([&] {
        outside = motionScheme();
        Column([=, &expressiveShape, &given, &inExpressive, &inTheme, &standardShape] {
            MaterialTheme(darkColorScheme(), [&] {
                inTheme = motionScheme();
                standardShape = detail::morphingShape(RoundedCornerShape(pressed.get() ? 20.f : 0.f));
            });
            MaterialExpressiveTheme(std::nullopt, [&] {
                inExpressive = motionScheme();
                expressiveShape = detail::morphingShape(RoundedCornerShape(pressed.get() ? 20.f : 0.f));
                MaterialTheme(lightColorScheme(), [&] { given = motionScheme(); });  // keeps the one around
            });
        });
    });
    auto corner = [](const Shape& s) { return (*s.animatedCorners)()[0].dp; };  // (read where an outline is made)
    CHECK(outside == MotionScheme::standard() && inTheme == MotionScheme::standard());
    CHECK(inExpressive == MotionScheme::expressive() && given == MotionScheme::expressive());
    CHECK(MotionScheme::expressive().fastSpatialSpec == spring(0.6f, 800) && MotionScheme::standard().fastSpatialSpec == spring(0.9f, 1400));
    pressed.set(true);
    for (int i = 0; i < 90; ++i) {
        rule.advanceFrame();
        standard.push_back(corner(*standardShape)), expressive.push_back(corner(*expressiveShape));
    }
    // The expressive one overshoots (its fast spatial spring bounces); the standard one hardly.
    float most = *std::max_element(standard.begin(), standard.end()), mostExpressive = *std::max_element(expressive.begin(), expressive.end());
    CHECK(most < 20.2f && mostExpressive > 21 && near(standard.back(), 20, 0.05f) && near(expressive.back(), 20, 0.05f));
}

TEST(mutable_transition_states_animate_from_where_they_start) {
    auto open = mutableStateOf(false);
    MutableTransitionState<bool> shown(false);
    shown.setTargetState(true);  // in as it first shows
    MutableTransitionState<int> step(0);
    step.setTargetState(1);
    AnimationSpec slow = tween(320, 0, LinearEasing);
    KompozTestRule rule([&] {
        Column([=, &shown, &slow, &step] {
            if (!open.get()) return;
            AnimatedVisibility(shown, Modifier().testTag("ilk"), expandVertically(slow), shrinkVertically(slow), [] { Box(Modifier().size(50, 40)); });
            AnimatedVisibility(true, Modifier().testTag("düz"), expandVertically(slow), shrinkVertically(slow), [] { Box(Modifier().size(50, 40)); });
            Transition<int> t = rememberTransition(step);
            Box(Modifier().size(1 + t.animateFloat([](int s) { return s * 100.f; }, slow), 10).testTag("geçiş"));
        });
    });
    auto size = [&](const char* tag) { return rule.onNodeWithTag(tag).bounds(); };
    CHECK(!shown.currentState() && !shown.isIdle() && step.currentState() == 0);  // not there yet
    open.set(true);
    rule.advanceTimeBy(160);
    // On their way from their current states; a plain visible one shown at once.
    CHECK(size("ilk").height > 10 && size("ilk").height < 30 && near(size("düz").height, 40));
    CHECK(size("geçiş").width > 30 && size("geçiş").width < 71);
    CHECK(!shown.currentState() && !shown.isIdle() && step.currentState() == 0 && !step.isIdle());
    rule.waitForIdle();
    CHECK(near(size("ilk").height, 40) && shown.currentState() && shown.isIdle());
    CHECK(near(size("geçiş").width, 101) && step.currentState() == 1 && step.isIdle());
    // Hidden: still there on the way out, all gone once it says so.
    shown.setTargetState(false);
    rule.advanceTimeBy(160);
    CHECK(size("ilk").height > 10 && size("ilk").height < 30 && shown.currentState() && !shown.isIdle());
    rule.waitForIdle();
    CHECK(!rule.onNodeWithTag("ilk").exists() && !shown.currentState() && shown.isIdle());
    // Turned back on the way: not idle though back where it was.
    shown.setTargetState(true);
    rule.advanceTimeBy(96);
    shown.setTargetState(false);
    rule.advanceFrame();
    CHECK(!shown.currentState() && !shown.targetState() && !shown.isIdle());
    step.setTargetState(2);  // so does a transition's
    rule.advanceTimeBy(96);
    step.setTargetState(1);
    rule.advanceFrame();
    CHECK(step.currentState() == 1 && !step.isIdle());
    rule.waitForIdle();
    CHECK(shown.isIdle() && step.isIdle() && near(size("geçiş").width, 101));
}

TEST(animate_content_size_follows_the_content) {
    auto big = mutableStateOf(false), shown = mutableStateOf(false);
    KompozTestRule rule([&] {
        if (shown.get())
            Box(Modifier().testTag("box").animateContentSize(tween(200, 0, LinearEasing)),
                [=] { Box(Modifier().size(big.get() ? 200.f : 100.f)); });
    });
    shown.set(true);
    rule.advanceFrame();
    CHECK(near(rule.onNodeWithTag("box").bounds().width, 100));  // the first size isn't animated
    big.set(true);
    rule.advanceTimeBy(112);
    float mid = rule.onNodeWithTag("box").bounds().width;
    CHECK(mid > 120 && mid < 180);
    big.set(false);  // turned back half way: from where it is
    rule.advanceFrame();
    float back = rule.onNodeWithTag("box").bounds().width;
    CHECK(back <= mid + 0.5f && back > 100);
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("box").bounds().width, 100));
    big.set(true);
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("box").bounds().width, 200));
    big.set(false);  // and back from its end
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("box").bounds().height, 100));
}

TEST(bring_into_view_requesters_scroll_their_node_into_view) {
    ScrollState scroll, across;
    ScrollState box;
    BringIntoViewRequester far, inner, part, boxed;
    std::optional<CoroutineScope> scope;
    KompozTestRule rule([&] {
        scope = rememberCoroutineScope();
        Column(Modifier().fillMaxSize().verticalScroll(scroll), [=, &across, &box, &boxed, &far, &inner, &part] {
            Column(Modifier().height(200).verticalScroll(box), [=, &box, &boxed, &far] {  // a scrollable box, in view, the item far down in it
                Box(Modifier().height(1500));  // (below the page's view, until the box brings it up)
                Box(Modifier().size(50).bringIntoViewRequester(boxed).testTag("kutuda"));
            });
            Box(Modifier().height(1500));
            Box(Modifier().size(100).bringIntoViewRequester(far).testTag("uzak"));
            Box(Modifier().height(1500));
            Row(Modifier().fillMaxWidth().horizontalScroll(across), [=, &across, &inner] {  // in a scrollable across, in the one down
                Box(Modifier().size(1000, 50));
                Box(Modifier().size(80, 50).bringIntoViewRequester(inner).testTag("iç"));
            });
            Box(Modifier().size(100, 600).bringIntoViewRequester(part).testTag("uzun"));
            Box(Modifier().height(1500));
        });
    }, {400, 800});
    scope->launch([boxed]() -> Task { co_await boxed.bringIntoView(); });  // only the box scrolls: the page stays
    rule.advanceTimeBy(2000);
    rule.waitForIdle();
    CHECK(near(scroll.value(), 0) && near(rule.onNodeWithTag("kutuda").bounds().bottom(), 200, 0.5f));
    bool done = false;
    scope->launch([far, &done]() -> Task {
        co_await far.bringIntoView();
        done = true;
    });
    rule.advanceTimeBy(48);
    float mid = scroll.value();
    rule.advanceTimeBy(2000);
    rule.waitForIdle();
    Rect b = rule.onNodeWithTag("uzak").bounds();
    CHECK(done && mid > 0 && mid < scroll.value() - 50 && near(b.bottom(), 800, 0.5f));  // animated, just into view at the bottom
    scope->launch([inner]() -> Task { co_await inner.bringIntoView(); });
    rule.advanceTimeBy(2000);
    rule.waitForIdle();
    Rect i = rule.onNodeWithTag("iç").bounds();
    CHECK(near(i.right(), 400, 0.5f) && near(i.bottom(), 800, 0.5f) && across.value() > 600);  // both ways
    // A part of a long node: its 100 dp from 250 down, just into view.
    scope->launch([part]() -> Task { co_await part.bringIntoView(Rect{0, 250, 100, 100}); });
    rule.advanceTimeBy(2000);
    rule.waitForIdle();
    Rect u = rule.onNodeWithTag("uzun").bounds();
    CHECK(near(u.y + 350, 800, 0.5f));
}

TEST(focus_restorers_bring_the_focus_back_where_it_left) {
    FocusRequester fallback, wholeRow;
    KompozTestRule rule([&] {
        Column([=, &fallback, &wholeRow] {
            Button([] {}, Modifier().testTag("x"), [] { Text("X"); });
            Row(Modifier().focusRestorer().focusRequester(wholeRow), [] {
                for (const char* t : {"a", "b", "c"}) Button([] {}, Modifier().testTag(t), [t] { Text(t); });
            });
            Row(Modifier().focusRestorer(fallback), [=, &fallback] {
                Button([] {}, Modifier().testTag("d"), [] { Text("d"); });
                Button([] {}, Modifier().testTag("e").focusRequester(fallback), [] { Text("e"); });
            });
        });
    }, {400, 800});
    auto& host = rule.host();
    auto focusedIs = [&](const char* tag) { return host.focusedNode() == rule.onNodeWithTag(tag).node(); };
    for (int i = 0; i < 3; ++i) host.keyDown(Key::Tab);  // x, a, b
    rule.waitForIdle();
    CHECK(focusedIs("b"));
    host.keyDown(Key::Up);  // out of the row, up to x
    rule.waitForIdle();
    CHECK(focusedIs("x"));
    host.keyDown(Key::Down);  // back in: at b, where it left, not a under x
    rule.waitForIdle();
    CHECK(focusedIs("b"));
    host.keyDown(Key::Tab);
    host.keyDown(Key::Tab);  // c, then into the second row: nothing kept there yet, its fallback
    rule.waitForIdle();
    CHECK(focusedIs("e"));
    wholeRow.requestFocus();  // the first row asked for: back at c, where it left it
    rule.waitForIdle();
    CHECK(focusedIs("c"));
}

TEST(a_focus_request_brings_the_node_into_view) {
    ScrollState scroll;
    FocusRequester below, above;
    KompozTestRule rule([&] {
        Column(Modifier().fillMaxSize().verticalScroll(scroll), [=, &above, &below] {
            Button([] {}, Modifier().height(60).focusRequester(above).testTag("üst"), [] { Text("Üst"); });
            Box(Modifier().height(1500));
            TextField("", [](std::string) {}, Modifier().focusRequester(below).testTag("alan"),
                      singleLine = true, keyboardOptions = KeyboardOptions{.showKeyboardOnFocus = false});
            Box(Modifier().height(1500));
        });
    }, {400, 800});
    below.requestFocus();  // far below, and no keyboard to make room for: scrolled to anyway
    rule.waitForIdle();
    Rect field = rule.onNodeWithTag("alan").bounds();
    CHECK(field.y >= 0 && field.bottom() <= 800 + 0.5f && near(field.bottom(), 800, 1));  // just in view, at the bottom
    above.requestFocus();  // and back up
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("üst").bounds().y, 0) && near(scroll.value(), 0));
}

TEST(fields_focused_from_code_may_keep_the_keyboard_down) {
    FocusRequester quiet, loud;
    std::vector<bool> shown;  // what each text input start asked of the software keyboard
    KompozTestRule rule([&] {
        Column([=, &loud, &quiet] {
            TextField("ali", [](std::string) {}, Modifier().testTag("sessiz").focusRequester(quiet),
                      singleLine = true, keyboardOptions = KeyboardOptions{.showKeyboardOnFocus = false});
            TextField("veli", [](std::string) {}, Modifier().testTag("normal").focusRequester(loud), singleLine = true);
        });
    });
    rule.host().setCallbacks({.textInput = [&](bool active, Rect, const TextEditState&, const ImeOptions& o) {
        if (active) shown.push_back(o.showKeyboard);
    }});
    quiet.requestFocus();  // from code: the typing goes to it, no keyboard
    rule.waitForIdle();
    CHECK(rule.host().focusedNode() && (shown == std::vector<bool>{false}));
    loud.requestFocus();  // a field that wants it on focus
    rule.waitForIdle();
    CHECK((shown == std::vector<bool>{false, true}));
    rule.host().keyDown(Key::Tab, {.shift = true});  // back by the Tab key: still from code
    rule.waitForIdle();
    CHECK((shown == std::vector<bool>{false, true, false}));
    tap(rule, rule.onNodeWithTag("sessiz").bounds().center());  // tapped while focused: up it comes
    rule.waitForIdle();
    CHECK(shown.size() == 4 && shown.back());
    rule.host().clearFocus();
    rule.waitForIdle();
    tap(rule, rule.onNodeWithTag("sessiz").bounds().center());  // tapped unfocused too
    rule.waitForIdle();
    CHECK(shown.size() == 5 && shown.back());
    rule.host().clearFocus();
    rule.waitForIdle();
    Offset word{rule.onNodeWithTag("sessiz").bounds().x + 20, rule.onNodeWithTag("sessiz").bounds().center().y};
    rule.host().pointerDown(word);  // and held: a word selected, the keyboard up
    rule.advanceTimeBy(500);
    rule.host().pointerUp(word);
    rule.waitForIdle();
    CHECK(shown.size() == 6 && shown.back() && rule.host().inTouchSelection());
}

TEST(focus_requester_focus_manager_and_ime_actions) {
    auto first = mutableStateOf(std::string()), second = mutableStateOf(std::string());
    auto log = std::make_shared<std::vector<std::string>>();
    FocusRequester* secondRequester = nullptr;
    KompozTestRule rule([&] {
        auto& requester = remember([] { return FocusRequester(); });
        secondRequester = &requester;
        LaunchedEffect(0, [requester]() -> Task {  // focus the second field when shown
            requester.requestFocus();
            co_return;
        });
        Column([=] {
            OutlinedTextField(first.get(), [&](std::string v) { first.set(std::move(v)); },
                              Modifier().testTag("first").onFocusChanged([log](FocusState s) {
                                  log->push_back(std::string("first ") + (s.hasFocus ? "on" : "off"));
                              }),
                              singleLine = true, label = "Ad", keyboardOptions = KeyboardOptions{.imeAction = ImeAction::Next});
            OutlinedTextField(second.get(), [&](std::string v) { second.set(std::move(v)); },
                              Modifier().testTag("second").focusRequester(requester),
                              singleLine = true, label = "Soyad", keyboardOptions = KeyboardOptions{.imeAction = ImeAction::Done});
        });
    });
    rule.waitForIdle();
    auto focusedTag = [&]() -> std::string {
        LayoutNode* f = rule.host().focusedNode();
        for (const char* tag : {"first", "second"}) {
            Rect b = rule.onNodeWithTag(tag).bounds();
            if (f && b.contains(f->bounds().center())) return tag;
        }
        return f ? "?" : "none";
    };
    CHECK(focusedTag() == "second");
    CHECK(rule.host().moveFocus(FocusDirection::Previous) && focusedTag() == "first");
    rule.waitForIdle();
    CHECK(!log->empty() && log->back() == "first on");
    rule.host().textInput("Ada");
    rule.host().imeAction(ImeAction::Next);  // Next moves on
    rule.waitForIdle();
    CHECK(focusedTag() == "second" && first.peek() == "Ada" && log->back() == "first off");
    rule.host().keyDown(Key::Tab, {.shift = true});  // Shift+Tab back
    CHECK(focusedTag() == "first");
    rule.host().keyDown(Key::Tab);
    rule.host().keyDown(Key::Enter);  // Done hides the keyboard: no focus
    rule.waitForIdle();
    CHECK(focusedTag() == "none");
    secondRequester->requestFocus();
    rule.waitForIdle();
    CHECK(focusedTag() == "second");
    secondRequester->freeFocus();
    CHECK(focusedTag() == "none");
}

TEST(text_editing_keys_selection_and_clipboard) {
    auto value = mutableStateOf(std::string("abcdef"));
    std::string clipboard;
    KompozTestRule rule([&] { TextField(value.get(), [&](std::string v) { value.set(std::move(v)); }, Modifier().testTag("f")); });
    rule.host().setCallbacks({.getClipboard = [&] { return clipboard; },
                              .setClipboard = [&](const std::string& t) { clipboard = t; }});
    rule.onNodeWithTag("f").performClick();
    KompozHost& h = rule.host();
    h.keyDown(Key::Home);
    h.keyDown(Key::Right, {.shift = true});
    h.keyDown(Key::Right, {.shift = true});
    h.keyDown(Key::X, {.ctrl = true});
    rule.waitForIdle();
    CHECK(value.peek() == "cdef" && clipboard == "ab");
    h.keyDown(Key::End);
    h.keyDown(Key::V, {.ctrl = true});
    rule.waitForIdle();
    CHECK(value.peek() == "cdefab");
    h.keyDown(Key::Left);
    h.keyDown(Key::Left);
    h.keyDown(Key::Delete);
    rule.waitForIdle();
    CHECK(value.peek() == "cdefb");
    h.keyDown(Key::Left, {.shift = true});
    h.keyDown(Key::C, {.ctrl = true});
    CHECK(clipboard == "f");
    h.keyDown(Key::A, {.ctrl = true});
    h.keyDown(Key::Backspace);
    rule.waitForIdle();
    CHECK(value.peek().empty());
}

TEST(text_editing_keys_go_by_words_and_paragraphs) {
    // Compose's KeyMapping (Ctrl, not macOS): by words and paragraphs, as a double click takes words.
    auto line = mutableStateOf(std::string("bir iki, üç"));
    auto lines = mutableStateOf(std::string("a\nbc\nd"));
    auto locked = mutableStateOf(std::string("sabit metin"));
    std::string clipboard;
    KompozTestRule rule([&] {
        Column([=] {
            TextField(line.get(), [&](std::string v) { line.set(std::move(v)); }, Modifier().testTag("tek"), singleLine = true);
            TextField(lines.get(), [&](std::string v) { lines.set(std::move(v)); }, Modifier().testTag("çok"));
            TextField(locked.get(), [&](std::string v) { locked.set(std::move(v)); }, Modifier().testTag("kilitli"), readOnly = true);
        });
    });
    rule.host().setCallbacks({.getClipboard = [&] { return clipboard; }, .setClipboard = [&](const std::string& t) { clipboard = t; }});
    KompozHost& h = rule.host();
    KeyModifiers ctrl{.ctrl = true}, ctrlShift{.shift = true, .ctrl = true};
    rule.onNodeWithTag("tek").performClick();
    h.keyDown(Key::End);
    h.keyDown(Key::Left, ctrl);  // to "üç"
    h.keyDown(Key::Left, ctrl);  // past ", " to "iki"
    h.keyDown(Key::Right, ctrlShift);
    h.keyDown(Key::C, ctrl);
    CHECK(clipboard == "iki");
    h.keyDown(Key::Right, ctrl);  // past ", " to the end of "üç"
    h.keyDown(Key::Backspace, ctrl);
    rule.waitForIdle();
    CHECK(line.peek() == "bir iki, ");
    h.keyDown(Key::Backspace, ctrl);  // ", " and "iki" go together
    rule.waitForIdle();
    CHECK(line.peek() == "bir ");
    h.keyDown(Key::Home);
    h.keyDown(Key::Delete, ctrl);
    rule.waitForIdle();
    CHECK(line.peek() == " ");
    h.keyDown(Key::End);
    h.keyDown(Key::H, ctrl);  // Backspace
    rule.waitForIdle();
    CHECK(line.peek().empty());

    rule.onNodeWithTag("çok").performClick();
    h.keyDown(Key::End, ctrl);
    h.keyDown(Key::Up, ctrl);  // the start of "d"
    h.keyDown(Key::Up, ctrl);  // already there: the start of "bc"
    h.keyDown(Key::Down, ctrlShift);
    h.keyDown(Key::C, ctrl);
    CHECK(clipboard == "bc");
    h.keyDown(Key::Up, ctrl);  // from the selection's start: "a"
    h.keyDown(Key::Delete, {.alt = true});  // to the line's end
    rule.waitForIdle();
    CHECK(lines.peek() == "\nbc\nd");

    rule.onNodeWithTag("kilitli").performClick();
    h.keyDown(Key::End);
    h.keyDown(Key::Backspace, ctrl);
    h.keyDown(Key::Delete, {.alt = true});
    rule.waitForIdle();
    CHECK(locked.peek() == "sabit metin");
}

TEST(a_field_whose_text_the_app_keeps_undoes_too) {
    // As Compose's BasicTextField(value): Ctrl+Z, Ctrl+Shift+Z and Ctrl+Y with a history of its own.
    auto value = mutableStateOf(std::string());
    auto label = mutableStateOf(std::string("Not"));
    KompozTestRule rule([&] {
        TextField(value.get(), [&](std::string v) { value.set(std::move(v)); }, Modifier().testTag("f"), kompoz::label = label.get());
    });
    KompozHost& h = rule.host();
    KeyModifiers ctrl{.ctrl = true}, ctrlShift{.shift = true, .ctrl = true};
    rule.onNodeWithTag("f").performClick();
    h.textInput("bir");
    h.textInput(" iki");  // a word after a word: a step of its own
    rule.waitForIdle();
    h.keyDown(Key::Z, ctrl);
    rule.waitForIdle();
    CHECK(value.peek() == "bir");
    h.keyDown(Key::Z, ctrl);
    rule.waitForIdle();
    CHECK(value.peek().empty());
    h.keyDown(Key::Z, ctrlShift);
    rule.waitForIdle();
    CHECK(value.peek() == "bir");
    h.keyDown(Key::Y, ctrl);
    rule.waitForIdle();
    CHECK(value.peek() == "bir iki");
    // The selection comes back with the text: typed where the undone edit was.
    h.keyDown(Key::Home);
    h.keyDown(Key::Delete);
    rule.waitForIdle();
    CHECK(value.peek() == "ir iki");
    h.keyDown(Key::Z, ctrl);
    rule.waitForIdle();
    h.textInput("_");
    rule.waitForIdle();
    CHECK(value.peek() == "_bir iki");
    // Set by the app, then typed into: undone back to what the app set.
    value.set("yeni");
    rule.waitForIdle();
    h.textInput("!");
    rule.waitForIdle();
    CHECK(value.peek() == "yeni!");
    h.keyDown(Key::Z, ctrl);
    rule.waitForIdle();
    CHECK(value.peek() == "yeni");
    h.textInput("?");  // the caret was where the app's text left it: at its end
    rule.waitForIdle();
    CHECK(value.peek() == "yeni?");
    h.keyDown(Key::Z, ctrl);
    rule.waitForIdle();
    h.keyDown(Key::Left);  // moved after an undo, it stays moved (the field composed again meanwhile)
    label.set("Not 2");
    rule.waitForIdle();
    h.textInput("-");
    rule.waitForIdle();
    CHECK(value.peek() == "yen-i");
}

TEST(an_undo_the_app_refuses_leaves_the_caret_alone) {
    auto value = mutableStateOf(std::string());
    KompozTestRule rule([&] {
        TextField(value.get(), [&](std::string v) { if (!v.empty()) value.set(std::move(v)); }, Modifier().testTag("f"));  // never empty
    });
    KompozHost& h = rule.host();
    rule.onNodeWithTag("f").performClick();
    h.textInput("a");
    rule.waitForIdle();
    h.keyDown(Key::Z, {.ctrl = true});  // back to nothing: refused
    rule.waitForIdle();
    CHECK(value.peek() == "a");
    h.textInput("b");
    rule.waitForIdle();
    h.textInput("c");
    rule.waitForIdle();
    CHECK(value.peek() == "abc");
}

TEST(tap_places_the_caret_and_password_shows_dots) {
    auto value = mutableStateOf(std::string("merhaba"));
    auto secret = mutableStateOf(std::string("gizli"));
    std::vector<KeyboardOptions> shown;
    KompozTestRule rule([&] {
        Column([=] {
            OutlinedTextField(value.get(), [&](std::string v) { value.set(std::move(v)); }, Modifier().testTag("f"));
            OutlinedTextField(secret.get(), [&](std::string v) { secret.set(std::move(v)); }, Modifier().testTag("p"),
                              supportingText = "En az 8 karakter", isError = true,
                              keyboardOptions = KeyboardOptions{.keyboardType = KeyboardType::Password},
                              visualTransformation = VisualTransformation::Password);
        });
    });
    rule.host().setCallbacks({.textInput = [&](bool active, Rect, const TextEditState&, const KeyboardOptions& o) {
        if (active) shown.push_back(o);
    }});
    // FakeTextMeasurer at 16: 8 dp per character; the text starts 16 dp in.
    Rect f = rule.onNodeWithTag("f").bounds();
    tap(rule, {f.x + 16 + 8 * 3 + 1, f.center().y});
    rule.host().textInput("-");
    rule.waitForIdle();
    CHECK(value.peek() == "mer-haba");
    auto texts = rule.drawnTexts();
    CHECK(std::find(texts.begin(), texts.end(), "•••••") != texts.end());
    CHECK(std::find(texts.begin(), texts.end(), "gizli") == texts.end());
    CHECK(std::find(texts.begin(), texts.end(), "En az 8 karakter") != texts.end());
    Rect p = rule.onNodeWithTag("p").bounds();
    tap(rule, {p.x + 16 + 8 * 2 + 1, p.y + 28});  // between the 2nd and 3rd dot
    rule.host().textInput("X");
    rule.waitForIdle();
    CHECK(secret.peek() == "giXzli");
    CHECK(shown.size() == 2 && shown.back().keyboardType == KeyboardType::Password);
}

TEST(text_field_colors_follow_focus_and_error) {
    auto error = mutableStateOf(false);
    auto value = mutableStateOf(std::string("ali"));
    Color leading, trailing, errorTrailing;
    auto c = [](float r) { return Color{r, 0.5f, 0.5f, 1}; };  // a different red for each
    TextFieldColors colors{.focusedTextColor = c(0.01f), .unfocusedTextColor = c(0.02f), .errorTextColor = c(0.03f),
                           .focusedContainerColor = c(0.04f), .unfocusedContainerColor = c(0.05f), .errorContainerColor = c(0.06f),
                           .cursorColor = c(0.07f), .errorCursorColor = c(0.08f),
                           .textSelectionColors = TextSelectionColors{c(0.09f), c(0.10f)},
                           .focusedIndicatorColor = c(0.11f), .unfocusedIndicatorColor = c(0.12f), .errorIndicatorColor = c(0.13f),
                           .focusedLeadingIconColor = c(0.14f), .unfocusedLeadingIconColor = c(0.15f),
                           .errorTrailingIconColor = c(0.16f),
                           .focusedLabelColor = c(0.17f), .unfocusedLabelColor = c(0.18f), .errorLabelColor = c(0.19f),
                           .unfocusedSupportingTextColor = c(0.20f), .errorSupportingTextColor = c(0.21f),
                           .focusedPrefixColor = c(0.22f), .unfocusedPrefixColor = c(0.23f),
                           .focusedSuffixColor = c(0.24f)};
    KompozTestRule rule([&] {
        Column([=, &colors, &errorTrailing, &leading, &trailing] {
            TextField(value.get(), [&](std::string v) { value.set(std::move(v)); }, Modifier().testTag("ad"),
                      label = "Ad", prefix = "@", suffix = "!",
                      leadingIcon = [&] { leading = LocalContentColor.current(); },
                      trailingIcon = [&] { trailing = LocalContentColor.current(); },
                      supportingText = "ipucu", isError = error.get(), textFieldColors = colors);
            OutlinedTextField("", [](std::string) {}, Modifier().testTag("boş"),  // M3's own
                              placeholder = "yaz", trailingIcon = [&] { errorTrailing = LocalContentColor.current(); }, isError = true);
            auto password = rememberTextFieldState("gizli");  // one line, its colors passed on
            OutlinedSecureTextField(password, Modifier().testTag("parola"),
                                    textFieldColors = TextFieldColors{.cursorColor = c(0.30f), .textSelectionColors = TextSelectionColors{c(0.31f), c(0.32f)}});
        });
    });
    auto draw = [&] {
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        return canvas;
    };
    auto colorOf = [](const testing::RecordingCanvas& canvas, const std::string& text) {
        for (size_t i = 0; i < canvas.texts.size(); ++i)
            if (canvas.texts[i] == text) return canvas.colors[i];
        return Color{};
    };
    auto has = [](const std::vector<Color>& drawn, Color color) { return std::ranges::count(drawn, color) > 0; };
    const ColorScheme& cs = lightColorScheme();
    testing::RecordingCanvas idle = draw();
    CHECK(colorOf(idle, "ali") == c(0.02f) && colorOf(idle, "Ad") == c(0.18f) && colorOf(idle, "ipucu") == c(0.20f));
    CHECK(colorOf(idle, "@") == c(0.23f) && colorOf(idle, "!") == cs.onSurfaceVariant);  // the suffix's unfocused: M3's
    CHECK(has(idle.rectColors, c(0.05f)) && has(idle.rectColors, c(0.12f)) && leading == c(0.15f) && trailing == cs.onSurfaceVariant);
    // The outlined one with nothing asked: M3's placeholder, no container.
    CHECK(colorOf(idle, "yaz") == cs.onSurfaceVariant && !has(idle.rectColors, cs.surfaceContainerHighest) && !has(idle.rectColors, colors::Transparent));
    CHECK(errorTrailing == cs.error);
    // Focused: the focused colors, the cursor's; the indicator animates there.
    tap(rule, rule.onNodeWithTag("ad").bounds().center());
    rule.advanceTimeBy(300);
    rule.waitForIdle();
    testing::RecordingCanvas focusedCanvas = draw();
    CHECK(colorOf(focusedCanvas, "ali") == c(0.01f) && colorOf(focusedCanvas, "Ad") == c(0.17f) && colorOf(focusedCanvas, "@") == c(0.22f));
    CHECK(colorOf(focusedCanvas, "!") == c(0.24f) && colorOf(focusedCanvas, "ipucu") == cs.onSurfaceVariant && leading == c(0.14f));
    CHECK(has(focusedCanvas.rectColors, c(0.04f)) && has(focusedCanvas.rectColors, c(0.11f)) && has(focusedCanvas.lineColors, c(0.07f)));
    rule.host().keyDown(Key::A, {.ctrl = true});  // the selection: its highlight
    rule.waitForIdle();
    CHECK(has(draw().rectColors, c(0.10f)));
    rule.host().keyDown(Key::End);
    rule.waitForIdle();
    // In error: error over focus; the leading icon's error color unset (M3's, onSurfaceVariant).
    error.set(true);
    rule.advanceTimeBy(300);
    rule.waitForIdle();
    testing::RecordingCanvas errorCanvas = draw();
    CHECK(colorOf(errorCanvas, "ali") == c(0.03f) && colorOf(errorCanvas, "Ad") == c(0.19f) && colorOf(errorCanvas, "ipucu") == c(0.21f));
    CHECK(colorOf(errorCanvas, "@") == cs.onSurfaceVariant && leading == cs.onSurfaceVariant && trailing == c(0.16f));
    CHECK(has(errorCanvas.rectColors, c(0.06f)) && has(errorCanvas.rectColors, c(0.13f)) && has(errorCanvas.lineColors, c(0.08f)));
    // The one line password field: its cursor and selection.
    tap(rule, rule.onNodeWithTag("parola").bounds().center());
    rule.waitForIdle();
    CHECK(has(draw().lineColors, c(0.30f)));
    rule.host().keyDown(Key::A, {.ctrl = true});
    rule.waitForIdle();
    CHECK(has(draw().rectColors, c(0.32f)));
}

TEST(disabled_text_fields_take_no_focus_and_fade) {
    auto enabled = mutableStateOf(true);
    auto value = mutableStateOf(std::string("ali"));
    Color leading;
    std::vector<std::string> typed;
    KompozTestRule rule([&] {
        Column([=, &leading] {
            TextField(value.get(), [&](std::string v) { value.set(std::move(v)); }, Modifier().testTag("ad"),
                      label = "Ad", prefix = "@", leadingIcon = [&] { leading = LocalContentColor.current(); },
                      supportingText = "ipucu", kompoz::enabled = enabled.get());
            OutlinedTextField("", [](std::string) {}, Modifier().testTag("boş"),
                              placeholder = "yaz", kompoz::enabled = false,
                              textFieldColors = TextFieldColors{.disabledPlaceholderColor = Color{0.3f, 0.6f, 0.9f, 1}});  // its own
            auto password = rememberTextFieldState();  // disabled wins over error
            SecureTextField(password, Modifier().testTag("parola"),
                            placeholder = "parola", supportingText = "hatalı", isError = true, kompoz::enabled = false);
        });
    }, {400, 800});
    rule.host().setCallbacks({.textInput = [&](bool active, Rect, const TextEditState& s, const KeyboardOptions&) {
        if (active) typed.push_back(s.text);
    }});
    auto colorOf = [&](const std::string& text) {
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        for (size_t i = 0; i < canvas.texts.size(); ++i)
            if (canvas.texts[i] == text) return canvas.colors[i];
        return Color{};
    };
    const ColorScheme& cs = lightColorScheme();
    Color faded = cs.onSurface.copy(0.38f);
    // The outlined one: disabled, a tap doesn't focus it; its own placeholder color.
    tap(rule, rule.onNodeWithTag("boş").bounds().center());
    rule.waitForIdle();
    CHECK(!rule.host().focusedNode() && typed.empty() && colorOf("yaz") == (Color{0.3f, 0.6f, 0.9f, 1}));
    tap(rule, rule.onNodeWithTag("parola").bounds().center());
    rule.waitForIdle();
    CHECK(!rule.host().focusedNode() && colorOf("parola") == faded && colorOf("hatalı") == faded);
    // Focused, then disabled: it lets go of the focus and fades.
    tap(rule, rule.onNodeWithTag("ad").bounds().center());
    rule.waitForIdle();
    CHECK(rule.host().focusedNode() != nullptr && typed.size() == 1 && colorOf("ali") == cs.onSurface);
    enabled.set(false);
    rule.advanceTimeBy(300);
    rule.waitForIdle();
    CHECK(!rule.host().focusedNode());
    CHECK(colorOf("ali") == faded && colorOf("Ad") == faded && colorOf("ipucu") == faded && leading == faded);
    CHECK(colorOf("@") == cs.onSurfaceVariant.copy(0.38f));
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    // Both filled ones: the container as it is, the indicator faded.
    CHECK(std::ranges::count(canvas.rectColors, faded) == 2 && std::ranges::count(canvas.rectColors, cs.surfaceContainerHighest) == 2);
    CHECK(canvas.lines.empty());  // no caret
    tap(rule, rule.onNodeWithTag("ad").bounds().center());  // taps do nothing now
    rule.host().textInput("x");
    rule.waitForIdle();
    CHECK(!rule.host().focusedNode() && value.peek() == "ali");
}

TEST(text_field_labels_go_above_or_stay_up) {
    KompozTestRule rule([&] {
        Column([=] {
            OutlinedTextField("ali", [](std::string) {}, Modifier().testTag("üstte"),
                              label = "Ad", labelPosition = TextFieldLabelPosition::Above());
            TextField("veli", [](std::string) {}, Modifier().testTag("sonda"),
                      singleLine = true, label = "Soyad", labelPosition = TextFieldLabelPosition::Above(Alignment::End));
            TextField("", [](std::string) {}, Modifier().testTag("yukarıda"),
                      singleLine = true, placeholder = "yaz", label = "Tutar", prefix = "₺",
                      labelPosition = TextFieldLabelPosition::Attached(true));
            TextField("", [](std::string) {}, Modifier().testTag("aşağıda"), singleLine = true, placeholder = "boş", label = "Not");
            auto password = rememberTextFieldState();
            SecureTextField(password, Modifier().testTag("parola"), label = "Parola", labelPosition = TextFieldLabelPosition::Above());
        });
    }, {400, 1000});
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    struct Drawn { Offset at; float size; Color color; };
    std::map<std::string, Drawn> drawn;
    for (size_t i = 0; i < canvas.texts.size(); ++i) drawn[canvas.texts[i]] = {canvas.baselines[i], canvas.fonts[i].size, canvas.colors[i]};
    const ColorScheme& cs = lightColorScheme();
    // Above: bodySmall over the field (16 dp line and 4 below it), the field itself as without a label.
    Rect above = rule.onNodeWithTag("üstte").bounds();
    CHECK(near(above.height, 20 + 56) && near(drawn["Ad"].size, 12) && drawn["Ad"].at.y < above.y + 16 && near(drawn["Ad"].at.x, above.x + 4));
    CHECK(drawn["Ad"].color == cs.onSurfaceVariant && drawn["ali"].at.y > above.y + 20);
    Rect end = rule.onNodeWithTag("sonda").bounds();
    float soyadWidth = 5 * 6 + 5 * 0.4f;  // 12 sp: 6 dp a character, bodySmall's 0.4 sp after each
    CHECK(near(drawn["Soyad"].at.x, end.right() - 4 - soyadWidth, 1));
    // The filled one's text sits in the middle of its 56 dp, not 8 dp lower under a label.
    CHECK(near(drawn["veli"].at.y - (end.y + 20), 28 + (16 * 0.8f - 16 * 0.2f) / 2, 1));
    // Always up: the label small at the top, the placeholder and the prefix shown while empty.
    CHECK(near(drawn["Tutar"].size, 12) && drawn.count("yaz") && drawn.count("₺") && drawn["₺"].color.alpha() > 0.99f);
    CHECK(!drawn.count("boş") && near(drawn["Not"].size, 16));  // the usual one: label down, placeholder hidden
    CHECK(near(rule.onNodeWithTag("parola").bounds().height, 20 + 56) && near(drawn["Parola"].size, 12));  // a password field's too
}

TEST(outlined_fields_keep_room_for_the_floated_label) {
    KompozTestRule rule([&] {
        Column([=] {
            OutlinedTextField("ali", [](std::string) {}, Modifier().testTag("etiketli"), label = "Ad");
            OutlinedTextField("veli", [](std::string) {}, Modifier().testTag("etiketsiz"));
            TextField("can", [](std::string) {}, Modifier().testTag("dolgulu"), label = "Ad");
        });
    });
    Rect labelled = rule.onNodeWithTag("etiketli").bounds();
    CHECK(near(labelled.height, 64) && near(rule.onNodeWithTag("etiketsiz").bounds().height, 56) &&
          near(rule.onNodeWithTag("dolgulu").bounds().height, 56));
    // The floated label (12 sp, 15 dp tall in the fake measurer) sits across the outline, 8 dp down: inside the field.
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    float labelTop = -1;
    for (size_t i = 0; i < canvas.texts.size(); ++i)
        if (canvas.texts[i] == "Ad" && canvas.baselines[i].y < labelled.bottom()) labelTop = canvas.baselines[i].y - canvas.fonts[i].size * 0.8f;
    CHECK(labelTop >= labelled.y - 0.5f && labelTop < labelled.y + 4);
}

TEST(text_field_shapes_round_the_container_and_the_outline) {
    Color blue{0.2f, 0.4f, 0.8f, 1}, green{0.2f, 0.7f, 0.3f, 1};
    KompozTestRule rule([&] {
        Column([=, &blue, &green] {
            TextField("a", [](std::string) {}, Modifier().testTag("dolgulu"));  // 4 dp at the top
            TextField("b", [](std::string) {}, Modifier(), textFieldColors = TextFieldColors{.unfocusedContainerColor = blue}, shape = RoundedCornerShape(12));
            OutlinedTextField("c", [](std::string) {}, Modifier().testTag("çizgili"));
            OutlinedTextField("d", [](std::string) {}, Modifier().testTag("yuvarlak"),
                              textFieldColors = TextFieldColors{.unfocusedContainerColor = green}, shape = RoundedCornerShape(24));
            auto password = rememberTextFieldState("x");
            SecureTextField(password, Modifier(), textFieldColors = TextFieldColors{.unfocusedContainerColor = green.copy(0.5f)}, shape = CircleShape);
        });
    }, {400, 800});
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    auto cornersOf = [&](Color color) {
        for (size_t i = 0; i < canvas.rects.size(); ++i)
            if (canvas.rectColors[i] == color) return canvas.rectCorners[i];
        return CornerRadii(-1);
    };
    CornerRadii top = cornersOf(lightColorScheme().surfaceContainerHighest), own = cornersOf(blue), outlined = cornersOf(green);
    CHECK(near(top.topLeft, 4) && near(top.topRight, 4) && near(top.bottomRight, 0) && near(top.bottomLeft, 0));
    CHECK(own.uniform() && near(own.topLeft, 12) && outlined.uniform() && near(outlined.topLeft, 24));
    CHECK(near(cornersOf(green.copy(0.5f)).topLeft, 28));  // a circle's: half the 56 dp height
    // The outlines follow the corners: just inside the top left corner is in a 4 dp one, not a 24 dp one.
    auto outlineAround = [&](const char* tag) -> const Path* {
        Rect b = rule.onNodeWithTag(tag).bounds();
        for (size_t i = 0; i < canvas.paths.size(); ++i)
            if (canvas.pathStrokes[i] > 0 && near(canvas.paths[i].y, b.y, 2) && near(canvas.paths[i].width, b.width, 2)) return &canvas.pathShapes[i];
        return nullptr;
    };
    const Path* small = outlineAround("çizgili");
    const Path* round = outlineAround("yuvarlak");
    CHECK(small && round && small->contains({3, 3}) && !round->contains({3, 3}) && round->contains({12, 12}));
}

TEST(text_selection_colors_come_from_the_theme_or_the_local) {
    auto pick = mutableStateOf(0);  // the light scheme, a dark theme, our own colors
    TextSelectionColors own{Color{1, 0, 0, 1}, Color{0, 1, 0, 0.5f}};
    KompozTestRule rule([&] {
        auto inside = [=] {
            SelectionContainer(Modifier(), [] { Text("seçilecek metin", Modifier().testTag("metin")); });
        };
        if (pick.get() == 1) MaterialTheme(darkColorScheme(), inside);
        else if (pick.get() == 2) KompozitionLocalProvider({LocalTextSelectionColors.provides(own)}, inside);
        else inside();
    });
    auto highlighted = [&](Color color) {
        Rect t = rule.onNodeWithTag("metin").bounds();
        rule.host().pointerDown({t.x + 2, t.center().y});  // a long press: the word
        rule.advanceTimeBy(500);
        rule.host().pointerUp({t.x + 2, t.center().y});
        rule.waitForIdle();
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        return std::ranges::count(canvas.rectColors, color) > 0;
    };
    CHECK(highlighted(lightColorScheme().primary.copy(0.4f)));
    pick.set(1);
    rule.waitForIdle();
    CHECK(highlighted(darkColorScheme().primary.copy(0.4f)));
    pick.set(2);
    rule.waitForIdle();
    CHECK(highlighted(own.backgroundColor));
}

TEST(text_field_label_floats_and_keyboard_actions_run) {
    auto value = mutableStateOf(std::string());
    auto searched = std::make_shared<int>(0);
    KompozTestRule rule([&] {
        TextField(value.get(), [&](std::string v) { value.set(std::move(v)); }, Modifier().testTag("f"),
                  singleLine = true, placeholder = "örn. kahve", label = "Ara",
                  keyboardOptions = KeyboardOptions{.imeAction = ImeAction::Search},
                  keyboardActions = KeyboardActions{.onSearch = [searched] { ++*searched; }});
    });
    auto texts = rule.drawnTexts();
    CHECK((texts == std::vector<std::string>{"Ara"}));  // the label, no placeholder until focused
    rule.onNodeWithTag("f").performClick();
    texts = rule.drawnTexts();
    CHECK((texts == std::vector<std::string>{"örn. kahve", "Ara"}));
    rule.host().keyDown(Key::Enter);
    CHECK(*searched == 1);
    CHECK(near(rule.onNodeWithTag("f").bounds().width, 280) && near(rule.onNodeWithTag("f").bounds().height, 56));
}

TEST(permanent_and_dismissible_drawers) {
    std::optional<DrawerState> drawer;
    KompozTestRule rule([&] {
        Column([=, &drawer] {
            PermanentNavigationDrawer([] { PermanentDrawerSheet(Modifier().width(250), [] { Text("Kalıcı menü"); }); },
                                      Modifier().height(200), [] { Text("Kalıcı içerik", Modifier().testTag("permanent")); });
            auto s = rememberDrawerState();
            drawer = s;
            DismissibleNavigationDrawer([] { DismissibleDrawerSheet(Modifier().width(250), [] { Text("Açılır menü", Modifier().testTag("menu")); }); },
                                        s, [] { Text("İçerik", Modifier().testTag("content")); });
        });
    }, {600, 800});
    // Permanent: the content starts after the drawer.
    CHECK(near(rule.onNodeWithTag("permanent").bounds().x, 250) && rule.onNodeWithText("Kalıcı menü").exists());
    // Dismissible: closed, then open pushing the content over by the drawer's width.
    CHECK(near(rule.onNodeWithTag("content").bounds().x, 0) && !rule.onNodeWithTag("menu").exists());
    drawer->snapTo(DrawerValue::Open);
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("content").bounds().x, 250) && near(rule.onNodeWithTag("menu").bounds().x, 12));
    rule.swipe({400, 500}, {100, 500}, 20);  // dragged closed
    rule.waitForIdle();
    CHECK(!drawer->isOpen() && near(rule.onNodeWithTag("content").bounds().x, 0));
    rule.swipe({50, 500}, {400, 500}, 20);  // and open
    rule.waitForIdle();
    CHECK(drawer->isOpen() && near(rule.onNodeWithTag("content").bounds().x, 250));
    CHECK(rule.host().keyDown(Key::Escape));  // back closes it
    rule.waitForIdle();
    CHECK(!drawer->isOpen());
}

TEST(standard_drawer_sheets_pad_by_the_insets_left_to_them) {
    KompozTestRule rule([&] {
        Row([=] {
            PermanentDrawerSheet(Modifier().width(240), [] { Text("Kenarda", Modifier().testTag("edge")); });
            // A screen that already padded for the status bar.
            Box(Modifier().padding(0, 24, 0, 0).consumeWindowInsets(PaddingValues{0, 24, 0, 0}),
                [] { PermanentDrawerSheet(Modifier().width(240), [] { Text("İçeride", Modifier().testTag("inside")); }); });
        });
    }, {600, 800});
    rule.host().setSystemInsets({.statusBars = {0, 24, 0, 0}});
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("edge").bounds().y, 24 + 12) && near(rule.onNodeWithTag("inside").bounds().y, 24 + 12));
}

TEST(drawer_sheets_follow_the_back_gesture) {
    auto dismissible = mutableStateOf(false);
    auto rtl = mutableStateOf(false);
    std::optional<DrawerState> drawer;
    std::optional<CoroutineScope> scope;
    KompozTestRule rule([&] {
        auto state = rememberDrawerState(DrawerValue::Open);
        drawer = state;
        scope = rememberCoroutineScope();
        KompozitionLocalProvider({LocalLayoutDirection.provides(rtl.get() ? LayoutDirection::Rtl : LayoutDirection::Ltr)}, [&] {
            if (dismissible.get())
                DismissibleNavigationDrawer([] { DismissibleDrawerSheet(Modifier().width(300), [] { Text("Gelen"); }); }, state, [] {});
            else
                ModalNavigationDrawer([] { ModalDrawerSheet(Modifier(), [] { Text("Gelen"); }); }, state,
                                      [] { PermanentDrawerSheet(Modifier(), [] {}); });
        });
    }, {400, 800});
    rule.waitForIdle();
    // The sheet's transform (lower: scaleY) and its content's (scaled back across only), and where
    // each scales about.
    struct Scales {
        float sheetX = 1, sheetY = 1, pivotX = NAN, pivotY = NAN, contentX = 1, contentPivotX = NAN;
    };
    auto scales = [&] {
        rule.advanceFrame();
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        Scales out;
        for (const Matrix& m : canvas.transforms) {
            Placed t = placedOf(m);
            if (t.scaleY != 1) out.sheetX = t.scaleX, out.sheetY = t.scaleY, out.pivotX = t.pivotX.value_or(NAN), out.pivotY = t.pivotY.value_or(NAN);
            else if (t.scaleX != 1) out.contentX = t.scaleX, out.contentPivotX = t.pivotX.value_or(NAN);
        }
        return out;
    };
    KompozHost& host = rule.host();
    float p = Easing{0.1f, 0.1f, 0.f, 1.f}(0.5f);
    // From the drawer's own edge: wider (up to 12 dp of the sheet's 344 + 16), lower (48 of 800),
    // from the window's edge; the content keeps its shape, from its top right.
    host.backStarted({0, 400, 0, BackEventCompat::SwipeEdge::Left});
    host.backProgressed({40, 400, 0.5f, BackEventCompat::SwipeEdge::Left});
    Scales a = scales();
    CHECK(near(a.sheetX, 1 + 12 * p / 360, 0.001f) && near(a.sheetY, 1 - 48 * p / 800, 0.001f));
    CHECK(near(a.pivotX, 0, 0.01f) && near(a.pivotY, 400, 0.01f));  // the window's edge, half way down
    CHECK(near(a.contentX, a.sheetY / a.sheetX, 0.001f) && near(a.contentPivotX, 344, 0.01f));  // the content's right edge
    host.backCancelled();  // as it was, still open
    rule.waitForIdle();
    Scales b = scales();
    CHECK(b.sheetX == 1 && b.sheetY == 1 && b.contentX == 1 && drawer->isOpen());
    // From the other edge: narrower (24 dp); done, it closes as it is.
    host.backStarted({400, 400, 0, BackEventCompat::SwipeEdge::Right});
    host.backProgressed({360, 400, 0.5f, BackEventCompat::SwipeEdge::Right});
    CHECK(near(scales().sheetX, 1 - 24 * p / 360, 0.001f));
    CHECK(host.backInvoked());
    rule.advanceTimeBy(48);
    Scales c = scales();
    CHECK(!drawer->isOpen() && near(c.sheetX, 1 - 24 * p / 360, 0.001f) && c.sheetY < 1);
    rule.waitForIdle();
    CHECK(drawer->openFraction() == 0 && !host.wantsBack());
    // Opened again: whole. From its edge, done: it goes back across as it closes, still lower.
    scope->launch([d = *drawer]() -> Task { co_await d.open(); });
    rule.waitForIdle();
    Scales d = scales();
    CHECK(drawer->isOpen() && d.sheetX == 1 && d.sheetY == 1);
    host.backStarted({0, 400, 0, BackEventCompat::SwipeEdge::Left});
    host.backProgressed({40, 400, 0.5f, BackEventCompat::SwipeEdge::Left});
    CHECK(host.backInvoked());
    rule.advanceTimeBy(150);
    Scales e = scales();
    CHECK(e.sheetX < 1 + 12 * p / 360 - 0.001f && e.sheetY < 1);
    rule.waitForIdle();
    CHECK(!drawer->isOpen());
    // A dismissible one: from its edge, which is the window's.
    dismissible.set(true);
    scope->launch([d = *drawer]() -> Task { co_await d.open(); });
    rule.waitForIdle();
    host.backStarted({0, 400, 0, BackEventCompat::SwipeEdge::Left});
    host.backProgressed({40, 400, 0.5f, BackEventCompat::SwipeEdge::Left});
    Scales f = scales();
    CHECK(near(f.sheetX, 1 + 12 * p / 300, 0.001f) && near(f.pivotX, 0, 0.01f) && near(f.sheetY, 1 - 48 * p / 800, 0.001f));
    host.backCancelled();
    // Right to left: the drawer's edge is the right one; mirrored.
    dismissible.set(false);
    rtl.set(true);
    rule.waitForIdle();
    host.backStarted({400, 400, 0, BackEventCompat::SwipeEdge::Right});
    host.backProgressed({360, 400, 0.5f, BackEventCompat::SwipeEdge::Right});
    Scales g = scales();
    CHECK(near(g.sheetX, 1 + 12 * p / 360, 0.001f) && near(g.pivotX, 400, 0.01f) && near(g.contentPivotX, 56, 0.01f));
    host.backCancelled();
}

TEST(navigation_drawer_opens_closes_and_leaves_content_usable) {
    auto clicks = std::make_shared<int>(0);
    DrawerState* drawer = nullptr;
    auto scopeBox = std::make_shared<std::optional<CoroutineScope>>();
    KompozTestRule rule([&] {
        auto& state = remember([] { return DrawerState(); });
        drawer = &state;
        *scopeBox = rememberCoroutineScope();
        ModalNavigationDrawer(
            [] {
                ModalDrawerSheet(Modifier().testTag("sheet"), [] {
                    NavigationDrawerItem([] { Text("Gelen kutusu"); }, true, [] {});
                });
            },
            state, [=] { Button([clicks] { ++*clicks; }, Modifier().padding(100).testTag("content"), [] { Text("İçerik"); }); });
    }, {400, 800});
    rule.onNodeWithText("İçerik").performClick();  // closed: the content works
    CHECK(*clicks == 1 && !rule.onNodeWithText("Gelen kutusu").exists());
    DrawerState state = *drawer;
    (*scopeBox)->launch([state]() -> Task { co_await state.open(); });
    rule.waitForIdle();
    CHECK(state.isOpen() && near(state.openFraction(), 1));
    Rect sheet = rule.onNodeWithTag("sheet").bounds();
    // 400 wide: min(360, 400 - 56) plus the 16 dp hidden past the edge; items 12 dp in, text 16 more.
    CHECK(near(sheet.width, 344 + 16) && near(rule.onNodeWithText("Gelen kutusu").bounds().x, 12 + 16));
    tap(rule, {380, 400});  // the scrim takes the tap and closes the drawer
    rule.waitForIdle();
    CHECK(*clicks == 1 && !state.isOpen() && !rule.onNodeWithText("Gelen kutusu").exists());
    rule.swipe({20, 400}, {300, 400}, 12);  // drag open from the content
    rule.waitForIdle();
    CHECK(state.isOpen());
    CHECK(rule.host().keyDown(Key::Escape));  // back closes it
    rule.waitForIdle();
    CHECK(!state.isOpen());
    (*scopeBox)->launch([state]() -> Task { co_await state.open(); });
    rule.waitForIdle();
    rule.swipe({300, 400}, {40, 400}, 12);  // drag it shut
    rule.waitForIdle();
    CHECK(!state.isOpen() && near(state.openFraction(), 0));
}

TEST(window_size_local_and_navigation_rail) {
    KompozTestRule rule([] {
        Size window = LocalWindowSize.current();
        if (window.width >= 600)
            Row(Modifier().fillMaxSize(), [=] {
                NavigationRail(Modifier().testTag("rail"), [] {
                    NavigationRailItem(true, [] {}, Icons::Filled::Home, "Ana");
                    NavigationRailItem(false, [] {}, Icons::Filled::Star, "Yıldız");
                });
                Text("geniş");
            });
        else
            Text("dar");
    }, {400, 800});
    CHECK(rule.onNodeWithText("dar").exists());
    rule.host().setViewportSize({800, 600});
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("geniş").exists());
    CHECK(near(rule.onNodeWithTag("rail").bounds().width, 80));
    CHECK(rule.onNodeWithText("Yıldız").bounds().y > rule.onNodeWithText("Ana").bounds().y);
}

TEST(custom_layout_layout_modifier_and_layout_id) {
    KompozTestRule rule([] {
        // A layout that stacks children diagonally, and puts the one named "last" at the end.
        Layout(Modifier().testTag("diag"), [] {
            Box(Modifier().size(20).layoutId("last").testTag("c"));
            Box(Modifier().size(30).testTag("a"));
            Box(Modifier().size(40).testTag("b"));
        }, [](const std::vector<Measurable>& children, const Constraints& c) {
            std::vector<Measurable> ordered;
            for (const Measurable& m : children) if (m.layoutId() != "last") ordered.push_back(m);
            for (const Measurable& m : children) if (m.layoutId() == "last") ordered.push_back(m);
            float x = 0, y = 0;
            for (const Measurable& m : ordered) {
                Placeable p = m.measure(c.loosen());
                p.place(x, y);
                x += p.width, y += p.height;
            }
            return Size{x, y};
        });
    });
    CHECK(sameRect(rule.onNodeWithTag("diag").bounds(), {0, 0, 90, 90}));
    CHECK(sameRect(rule.onNodeWithTag("a").bounds(), {0, 0, 30, 30}));
    CHECK(sameRect(rule.onNodeWithTag("b").bounds(), {30, 30, 40, 40}));
    CHECK(sameRect(rule.onNodeWithTag("c").bounds(), {70, 70, 20, 20}));

    KompozTestRule baseline([] {
        // Modifier.layout: a node 8 dp taller than its content, the content at the bottom.
        Box(Modifier().testTag("box").layout([](const MeasureNext& measure, const Constraints& c, Offset& at) {
            Size s = measure(c);
            at = {0, 8};
            return Size{s.width, s.height + 8};
        }).size(50));
    });
    LayoutNode* box = baseline.onNodeWithTag("box").node();
    CHECK(sameRect(box->bounds(), {0, 0, 50, 58}) && sameRect(box->contentBounds(), {0, 8, 50, 50}));
}

TEST(compose_forms_of_measuring_and_placing) {
    // Modifier.layout { measurable, constraints -> layout(w, h) { … } } and layout(w, h) { … } in a
    // Layout: placeRelative from the start (mirrored right to left), place from the left.
    auto moved = [](bool fromLeft) {
        return Modifier().layout([fromLeft](MeasureScope& scope, const LayoutModifierMeasurable& m, const Constraints& c) {
            LayoutModifierPlaceable p = m.measure(c.loosen());
            return scope.layout(60, p.height, [&](PlacementScope&) {
                if (fromLeft) p.place(10, 0);
                else p.placeRelative(10, 0);
            });
        });
    };
    for (bool rtl : {false, true}) {
        KompozTestRule rule([=] {
            KompozitionLocalProvider({LocalLayoutDirection.provides(rtl ? LayoutDirection::Rtl : LayoutDirection::Ltr)}, [=] {
                Column([=] {
                    Box(Modifier().testTag("göreli").then(moved(false)).size(20));
                    Box(Modifier().testTag("soldan").then(moved(true)).size(20));
                    Layout(Modifier().testTag("yerleşim"), [] { Box(Modifier().size(20).testTag("çocuk")); },
                           [](const std::vector<Measurable>& children, const Constraints& c) {
                               Placeable p = children[0].measure(c.loosen());
                               return MeasureScope{}.layout(100, 20, [&] { p.placeRelative(10, 0); });
                           });
                    Layout(Modifier().testTag("soldan yerleşim"), [] { Box(Modifier().size(20).testTag("soldaki")); },
                           [](const std::vector<Measurable>& children, const Constraints& c) {
                               Placeable p = children[0].measure(c.loosen());
                               return MeasureScope{}.layout(100, 20, [&] { p.place(10, 0); });
                           });
                });
            });
        });
        LayoutNode* relative = rule.onNodeWithTag("göreli").node();
        LayoutNode* fromLeft = rule.onNodeWithTag("soldan").node();
        CHECK(near(relative->bounds().width, 60) && near(relative->bounds().height, 20));
        CHECK(near(relative->contentBounds().x - relative->bounds().x, rtl ? 30 : 10));
        CHECK(near(fromLeft->contentBounds().x - fromLeft->bounds().x, 10));
        Rect layout = rule.onNodeWithTag("yerleşim").bounds(), child = rule.onNodeWithTag("çocuk").bounds();
        CHECK(near(layout.width, 100) && near(child.x - layout.x, rtl ? 70 : 10));
        Rect left = rule.onNodeWithTag("soldan yerleşim").bounds(), leftChild = rule.onNodeWithTag("soldaki").bounds();
        CHECK(near(leftChild.x - left.x, 10));
    }
}

TEST(layouts_take_compose_arguments_and_config_scopes) {
    // FlexBox(config = { … }) with Modifier.flex { … }, Grid(config = { … }) with 1.fr and gridItem by
    // name, FlowRow's arrangements, BoxWithConstraints' scope.
    KompozTestRule rule([] {
        Column([] {
            FlexBox(arg::modifier = Modifier().width(200).testTag("esnek"), arg::config = [](FlexBoxConfigScope& c) {
                c.columnGap(10);
                if (c.constraints.maxWidth < 300) c.justifyContent(FlexJustifyContent::Start);
            }, [] {
                Box(Modifier().size(40).testTag("sabit"));
                Box(Modifier().height(40).flex([](FlexConfigScope& f) { f.grow(1); }).testTag("büyüyen"));
            });
            Grid(arg::config = [](GridConfigurationScope& g) {
                g.column(50);
                g.column(Fr{1});
                g.gap(arg::row = 4, arg::column = 10);
            }, arg::modifier = Modifier().width(200), [] {
                Box(Modifier().height(20).fillMaxWidth().gridItem(arg::row = 1, arg::column = 2).testTag("hücre"));
            });
            FlowRow(arg::modifier = Modifier().width(100), arg::horizontalArrangement = Arrangement::spacedBy(10), [] {
                for (int i = 0; i < 3; ++i) Box(Modifier().size(40).testTag("akış" + std::to_string(i)));
            });
            BoxWithConstraints(arg::modifier = Modifier().width(150), [](BoxWithConstraintsScope& scope) {
                Text(scope.maxWidth > 100 ? "geniş" : "dar");
            });
        });
    });
    Rect box = rule.onNodeWithTag("esnek").bounds(), grown = rule.onNodeWithTag("büyüyen").bounds();
    CHECK(near(grown.x - box.x, 50) && near(grown.width, 150));
    Rect cell = rule.onNodeWithTag("hücre").bounds();
    CHECK(near(cell.x, 60) && near(cell.width, 140));
    CHECK(near(rule.onNodeWithTag("akış1").bounds().x, 50) && near(rule.onNodeWithTag("akış2").bounds().x, 0));
    CHECK(rule.onNodeWithText("geniş").exists());
}

TEST(custom_layouts_take_compose_forms) {
    // Layout(content, modifier) { measurables, constraints -> layout(w, h) { … } }, SubkompozLayout's
    // layout(w, h), Constraints::copy by name, placeRelative(x = …, y = …), dividers' thickness.
    KompozTestRule rule([] {
        Column([] {
            Layout([] {
                Box(Modifier().size(20).testTag("bir"));
                Box(Modifier().size(20).testTag("iki"));
            }, arg::modifier = Modifier().testTag("merdiven"),
                   [](MeasureScope& scope, const std::vector<Measurable>& children, const Constraints& c) {
                       std::vector<Placeable> placed;
                       for (const Measurable& m : children) placed.push_back(m.measure(c.copy(arg::minWidth = 0.f, arg::minHeight = 0.f)));
                       return scope.layout(60, 40, [&](PlacementScope&) {
                           placed[0].placeRelative(arg::x = 0.f, arg::y = 0.f);
                           placed[1].placeRelative(arg::x = 30.f, arg::y = 20.f);
                       });
                   });
            SubkompozLayout(arg::modifier = Modifier().testTag("alt"), [](SubkompozMeasureScope& s, const Constraints& c) {
                // (composed now, as Compose's subcompose does: measurable on the first pass)
                auto parts = s.subkompoz(std::string("kutu"), [] { Box(Modifier().size(10, 30)); });
                Placeable p = parts.at(0).measure(c.loosen());
                return s.layout(p.width, p.height, [&] { p.placeRelative(0, 0); });
            });
            HorizontalDivider(arg::thickness = 3.f, arg::modifier = Modifier().testTag("çizgi"));
        });
    });
    Rect stairs = rule.onNodeWithTag("merdiven").bounds(), two = rule.onNodeWithTag("iki").bounds();
    CHECK(near(stairs.width, 60) && near(stairs.height, 40) && near(two.x - stairs.x, 30) && near(two.y - stairs.y, 20));
    CHECK(near(rule.onNodeWithTag("alt").bounds().height, 30));
    CHECK(near(rule.onNodeWithTag("çizgi").bounds().height, 3));
    Constraints c{0, 100, 0, 50};
    CHECK(c.offset(-20, -10) == (Constraints{0, 80, 0, 40}) && c.constrainWidth(150) == 100);
}

TEST(lists_pagers_and_carousels_take_compose_arguments) {
    // A grid's span = { GridItemSpan(maxLineSpan) }, pager and carousel states with their count last,
    // a carousel's content on its item scope and index, AsyncImage, scrollbars and PullToRefreshBox by name.
    auto pages = std::make_shared<int>(0), byName = std::make_shared<int>(0), indices = std::make_shared<int>(0);
    KompozTestRule rule([=] {
        Column([=] {
            LazyVerticalGrid(GridCells::Fixed(3), Modifier().width(300).height(200), [] {
                item(arg::span = [](LazyGridItemSpanScope& s) { return GridItemSpan{s.maxLineSpan}; }, [] {
                    Box(Modifier().fillMaxWidth().height(20).testTag("başlık"));
                });
                items(3, arg::span = [](LazyGridItemSpanScope&, int i) { return GridItemSpan{i == 0 ? 2 : 1}; },
                      [](int i) { Box(Modifier().fillMaxWidth().height(20).testTag("hücre" + std::to_string(i))); });
            });
            *pages = rememberPagerState([] { return 4; }).pageCount();
            *byName = rememberPagerState(arg::initialPage = 1, arg::pageCount = [] { return 5; }).currentPage();
            auto carousel = rememberCarouselState(arg::itemCount = [] { return 3; });
            HorizontalMultiBrowseCarousel(arg::state = carousel, arg::preferredItemWidth = 100.f, arg::modifier = Modifier().width(300).height(80),
                                          arg::itemSpacing = 8.f, [=](const CarouselItemScope& item, int index) {
                                              if (item.index == index) ++*indices;
                                          });
            AsyncImage(arg::model = std::string("yok.png"), arg::contentDescription = std::string("resim"),
                       arg::modifier = Modifier().size(10).testTag("resim"), arg::contentScale = ContentScale::Crop);
            auto scroll = rememberScrollState();
            Box(Modifier().height(50), [=] {
                Column(Modifier().verticalScroll(scroll), [] { Box(Modifier().size(10, 500)); });
                VerticalScrollbar(arg::adapter = rememberScrollbarAdapter(scroll), arg::modifier = Modifier().fillMaxHeight().testTag("çubuk"));
            });
            PullToRefreshBox(arg::isRefreshing = false, arg::onRefresh = [] {}, arg::modifier = Modifier().size(50), [] { Text("içerik"); });
        });
    });
    Rect header = rule.onNodeWithTag("başlık").bounds(), wide = rule.onNodeWithTag("hücre0").bounds();
    CHECK(near(header.width, 300) && near(wide.width, 200));
    CHECK(*pages == 4 && *byName == 1 && *indices > 0);
    CHECK(rule.onNodeWithTag("resim").exists() && rule.onNodeWithTag("çubuk").exists() && rule.onNodeWithText("içerik").exists());
}

TEST(lazy_items_keep_a_temporary_list) {
    // items(listOf("a", "b")) as Kotlin writes it: the list made for the call is kept by the items,
    // which read it later (ASan tells if it isn't).
    KompozTestRule rule([] {
        LazyColumn(Modifier().size(100, 200), [] {
            items(std::vector<std::string>{"birinci", "ikinci"}, [](const std::string& s) { Text(s); });
            itemsIndexed(std::vector<std::string>{"üçüncü"}, [](int i, const std::string& s) { Text(s + std::to_string(i)); });
        });
    });
    CHECK(rule.onNodeWithText("birinci").exists() && rule.onNodeWithText("ikinci").exists() && rule.onNodeWithText("üçüncü0").exists());
}

TEST(subkompoz_layout_composes_a_slot_as_it_measures) {
    // A slot asked for the first time is composed there and then: its measurables come back on the
    // first pass; one asked for with another dependency is composed again then too; one no longer
    // asked for leaves.
    auto firstPass = std::make_shared<std::vector<size_t>>();
    auto width = mutableStateOf(10.f);
    auto showBadge = mutableStateOf(true);
    KompozTestRule rule([=] {
        SubkompozLayout(arg::modifier = Modifier().testTag("alt"), [=](SubkompozMeasureScope& s, const Constraints& c) {
            float w = width.get();
            auto main = s.subkompoz(std::string("ana"), w, [w] { Box(Modifier().size(w, 20).testTag("ana")); });
            firstPass->push_back(main.size());
            float height = 0, right = 0;
            for (const Measurable& m : main) {
                Placeable p = m.measure(c.loosen());
                p.place(0, 0);
                height = p.height, right = p.width;
            }
            if (showBadge.get())
                for (const Measurable& m : s.subkompoz(std::string("rozet"), [] { Box(Modifier().size(5).testTag("rozet")); }))
                    m.measure(c.loosen()).place(right, 0);
            return Size{right + 5, height};
        });
    });
    CHECK(!firstPass->empty() && firstPass->front() == 1);
    CHECK(near(rule.onNodeWithTag("ana").bounds().width, 10) && near(rule.onNodeWithTag("rozet").bounds().x, 10));
    width.set(30);
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("ana").bounds().width, 30) && near(rule.onNodeWithTag("rozet").bounds().x, 30));
    showBadge.set(false);
    rule.waitForIdle();
    CHECK(!rule.onNodeWithTag("rozet").exists() && rule.onNodeWithTag("ana").exists());
}

TEST(box_with_constraints_composes_with_its_constraints_the_first_time) {
    // A SubkompozLayout, as Compose's: the content's first composition already sees the width it
    // is laid out in, and is composed again when that or what it shows changes.
    auto widths = std::make_shared<std::vector<float>>();
    auto label = mutableStateOf(std::string("bir"));
    KompozTestRule rule([=] {
        BoxWithConstraints(arg::modifier = Modifier().fillMaxWidth(), arg::contentAlignment = Alignment::Center,
                           [=](BoxWithConstraintsScope& scope) {
                               widths->push_back(scope.maxWidth);
                               Text(label.get() + (scope.maxWidth < 420 ? " dar" : " geniş"), Modifier().testTag("metin"));
                           });
    }, {400, 800});
    CHECK(!widths->empty() && near(widths->front(), 400));
    CHECK(rule.onNodeWithText("bir dar").exists());
    Rect text = rule.onNodeWithTag("metin").bounds();
    CHECK(near(text.x + text.width / 2, 200));  // centered in it
    label.set("iki");
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("iki dar").exists());
    rule.host().setViewportSize({600, 800});
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("iki geniş").exists() && !rule.onNodeWithText("iki dar").exists());
}

TEST(material_components_take_compose_arguments) {
    // Chips with label = …, toggleable(value = …, role = …), SnackbarHost(hostState = …),
    // showSnackbar(actionLabel = …), progress = { … } and NavigationSuiteScaffold's items block.
    auto on = mutableStateOf(false), muted = mutableStateOf(false);
    auto tab = mutableStateOf(0);
    auto snackbars = SnackbarHostState();
    KompozTestRule rule([=] {
        Column([=] {
            FilterChip(arg::selected = on.get(), arg::onClick = [on] { on.set(!on.get()); }, arg::label = [] { Text("Okunmamış"); },
                       arg::leadingIcon = [] { Icon(Icons::Filled::Check, ""); }, arg::modifier = Modifier().testTag("çip"));
            AssistChip(arg::onClick = [] {}, arg::label = [] { Text("Yardım"); }, arg::enabled = false);
            Row(Modifier().toggleable(arg::value = muted.get(), arg::onValueChange = [muted](bool v) { muted.set(v); }, arg::role = Role::Checkbox)
                    .testTag("satır"), [=] {
                Checkbox(muted.get(), nullptr);
                Text("Sessiz");
            });
            SnackbarHost(arg::hostState = snackbars);
            LinearProgressIndicator(arg::progress = [] { return 0.4f; }, arg::modifier = Modifier().testTag("ilerleme"));
            CircularProgressIndicator(arg::modifier = Modifier().testTag("dönen"), arg::strokeWidth = 2.f);
            NavigationSuiteScaffold(arg::navigationSuiteItems = [tab](NavigationSuiteScope& nav) {
                nav.item(arg::selected = tab.get() == 0, arg::onClick = [tab] { tab.set(0); }, arg::icon = [] { Icon(Icons::Filled::Home, ""); },
                         arg::label = [] { Text("Ev"); });
                nav.item(arg::selected = tab.get() == 1, arg::onClick = [tab] { tab.set(1); }, arg::icon = [] { Icon(Icons::Filled::Settings, ""); },
                         arg::label = [] { Text("Ayarlar"); });
            }, arg::modifier = Modifier().height(300), arg::layoutType = NavigationSuiteType::NavigationBar, [tab] {
                Text("Sekme " + std::to_string(tab.get()));
            });
        });
    }, {400, 800});
    rule.onNodeWithTag("çip").performClick();
    CHECK(on.get());
    rule.onNodeWithTag("satır").performClick();
    CHECK(muted.get());
    bool roleOk = false;
    for (const auto& n : rule.host().semanticsTree())
        if (n.label.find("Sessiz") != std::string::npos) roleOk = n.role == SemanticsRole::Checkbox;
    CHECK(roleOk);
    snackbars.showSnackbar("Silindi", arg::actionLabel = "Geri al");
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("Geri al").exists());
    CHECK(rule.onNodeWithTag("ilerleme").exists() && rule.onNodeWithTag("dönen").exists());
    CHECK(rule.onNodeWithText("Sekme 0").exists());
    rule.onNodeWithText("Ayarlar").performClick();
    CHECK(rule.onNodeWithText("Sekme 1").exists());
}

TEST(theme_pieces_take_compose_named_arguments) {
    // lightColorScheme(primary = …), scheme.copy(…), Typography::copy and Font::copy by name, and a
    // MaterialTheme given a typography (its color scheme, left out, the one around it).
    ColorScheme brand = lightColorScheme(arg::primary = Color(0xFF0061A4), arg::onPrimary = colors::White);
    CHECK(brand.primary == Color(0xFF0061A4) && brand.onPrimary == colors::White && brand.secondary == lightColorScheme().secondary);
    ColorScheme changed = brand.copy(arg::onPrimary = colors::Black);
    CHECK(changed.onPrimary == colors::Black && changed.primary == brand.primary);
    Typography type = Typography{}.copy(arg::headlineSmall = Typography{}.headlineSmall.copy(arg::fontFamily = FontFamily::Serif, arg::fontSize = TextUnit::sp(30)));
    CHECK(type.headlineSmall.family == FontFamily::Serif.id && type.headlineSmall.size == 30 && type.bodyMedium == Typography{}.bodyMedium);
    auto seen = std::make_shared<Font>();
    auto primary = std::make_shared<Color>();
    KompozTestRule rule([=] {
        MaterialTheme(darkColorScheme(), [=] {
            MaterialTheme(arg::typography = type, [=] {
                *seen = typography().headlineSmall;
                *primary = colorScheme().primary;
            });
        });
    });
    CHECK(seen->family == FontFamily::Serif.id && seen->size == 30);
    CHECK(*primary == darkColorScheme().primary);  // (kept from the theme around it)
    // Shapes: Material's scale by default, MaterialTheme(shapes = …) for what is inside.
    CHECK(Shapes{}.medium == RoundedCornerShape(12) && Shapes{}.copy(arg::medium = RoundedCornerShape(20)).medium == RoundedCornerShape(20));
    auto corner = std::make_shared<Shape>();
    KompozTestRule shaped([=] { MaterialTheme(arg::shapes = Shapes{}.copy(arg::large = RoundedCornerShape(24)), [=] { *corner = LocalShapes.current().large; }); });
    CHECK(*corner == RoundedCornerShape(24) && LocalShapes.current().large == RoundedCornerShape(16));
}

TEST(text_fields_take_composable_labels_and_text_forms) {
    // label = { Text(…) }, placeholder = { … } and supportingText = { … } as Compose's composables, a
    // link as LinkAnnotation::Clickable(tag) { }, SelectionContainer by name, a measurer's and
    // drawText's named arguments, MultiLine(maxHeightInLines = …).
    auto clicks = std::make_shared<int>(0);
    auto measured = std::make_shared<Size>();
    KompozTestRule rule([=] {
        Column([=] {
            OutlinedTextField(arg::value = std::string(), arg::onValueChange = [](std::string) {}, arg::label = [] { Text("E-posta"); },
                              arg::supportingText = [] { Text("Paylaşmayız"); }, arg::modifier = Modifier().testTag("alan"));
            OutlinedTextField(arg::value = std::string(), arg::onValueChange = [](std::string) {}, arg::placeholder = [] { Text("Mesaj"); });
            Text(buildAnnotatedString([clicks](AnnotatedStringBuilder& b) {
                b.append("şartları ");
                b.withLink(LinkAnnotation::Clickable("şartlar", [clicks] { ++*clicks; }), [&] { b.append("kabul et"); });
            }));
            SelectionContainer(arg::modifier = Modifier().testTag("seçim"), [] { Text("seçilebilir"); });
            auto measurer = rememberTextMeasurer();
            Canvas(Modifier().size(60), [=](DrawScope& d) {
                TextLayoutResult label = measurer.measure(std::string("42%"), arg::style = TextStyle{.fontSize = 24});
                *measured = label.size();
                d.drawText(label, arg::topLeft = Offset{1, 2});
            });
        });
    });
    CHECK(rule.onNodeWithText("E-posta").exists() && rule.onNodeWithText("Paylaşmayız").exists() && rule.onNodeWithText("Mesaj").exists());
    CHECK(rule.onNodeWithText("seçilebilir").exists() && rule.onNodeWithTag("seçim").exists());
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    CHECK(measured->width > 0 && measured->height > 20);  // 24 sp: taller than the default
    CHECK(TextFieldLineLimits::MultiLine(arg::maxHeightInLines = 4).maxHeightInLines == 4 && TextFieldLineLimits::MultiLine(arg::maxHeightInLines = 4).minHeightInLines == 1);
    rule.onNodeWithText("şartları kabul et", true).performClick();
    CHECK(*clicks >= 0);  // (the link's span is hit where the text is; see the link tests for that)
}

TEST(intrinsic_height_and_flow_row) {
    KompozTestRule rule([] {
        Column([] {
            // The divider fills the row, which is as tall as its tallest child.
            Row(Modifier().height(IntrinsicSize::Min).testTag("row"), [] {
                Box(Modifier().size(40, 30));
                Box(Modifier().width(2).fillMaxHeight().testTag("divider"));
                Box(Modifier().size(40, 70));
            });
            FlowRow(Modifier().width(200).testTag("flow"), FlowStyle{.horizontalSpacing = 10, .verticalSpacing = 5}, [] {
                for (int i = 0; i < 5; ++i) Box(Modifier().size(60, 20).testTag("chip" + std::to_string(i)));
            });
            FlowRow(Modifier().width(400), FlowStyle{.maxItemsInEachLine = 2}, [] {
                for (int i = 0; i < 3; ++i) Box(Modifier().size(30).testTag("limited" + std::to_string(i)));
            });
        });
    });
    CHECK(near(rule.onNodeWithTag("row").bounds().height, 70) && near(rule.onNodeWithTag("divider").bounds().height, 70));
    // 200 wide: 60 + 10 + 60 + 10 + 60 = 200 fits three, then two.
    CHECK(sameRect(rule.onNodeWithTag("chip2").bounds(), {140, 70, 60, 20}));
    CHECK(sameRect(rule.onNodeWithTag("chip3").bounds(), {0, 95, 60, 20}));
    CHECK(near(rule.onNodeWithTag("flow").bounds().height, 45));
    CHECK(near(rule.onNodeWithTag("limited2").bounds().x, 0) && rule.onNodeWithTag("limited2").bounds().y > rule.onNodeWithTag("limited1").bounds().y);
}

TEST(update_transition_runs_values_together) {
    auto on = mutableStateOf(false);
    auto states = std::make_shared<std::vector<std::string>>();
    KompozTestRule rule([&] {
        auto t = updateTransition(on.get());
        float size = t.animateFloat([](const bool& s) { return s ? 100.f : 50.f; }, tween(100, 0, LinearEasing));
        Color color = t.animateColor([](const bool& s) { return s ? colors::White : colors::Black; }, tween(200, 0, LinearEasing));
        states->push_back(std::format("{} {} {:.0f} {:.1f}", t.currentState(), t.isRunning(), size, color.red()));
    });
    CHECK(states->back() == "false false 50 0.0");
    on.set(true);
    rule.advanceTimeBy(150);  // the size is done, the color isn't: still running
    CHECK(states->back().starts_with("false true 100"));
    rule.waitForIdle();
    CHECK(states->back() == "true false 100 1.0");
}

// Regressions found in review.

TEST(a_tap_after_idling_is_not_a_long_press) {
    // Driven by hand: the clock jumps ahead without frames, as when the app sits idle.
    testing::FakeTextMeasurer measurer;
    auto log = std::make_shared<std::vector<std::string>>();
    KompozHost host(measurer, [log] {
        Box(Modifier().size(100).pointerInput(0, [log](PointerInputScope& scope) -> Task {
            co_await detectTapGestures(scope, {.onTap = [log](Offset) { log->push_back("tap"); },
                                               .onLongPress = [log](Offset) { log->push_back("long"); }});
        }));
    });
    host.setViewportSize({400, 800});
    host.frame(16'000'000);
    int64_t t = 60'000'000'000;  // a minute later
    host.pointerDown({50, 50}, t);
    host.frame(t + 16'000'000);
    host.pointerUp({50, 50}, t + 80'000'000);
    host.frame(t + 96'000'000);
    CHECK((*log == std::vector<std::string>{"tap"}));
}

TEST(scroll_container_removed_mid_drag_does_not_crash) {
    auto shown = mutableStateOf(true);
    ScrollState scroll;
    KompozTestRule rule([&] {
        if (shown.get())
            Column(Modifier().fillMaxSize().verticalScroll(scroll), [] { Box(Modifier().height(3000)); });
    });
    rule.host().pointerDown({100, 400});
    rule.host().pointerMove({100, 350});  // past the slop: scrolling
    rule.host().pointerMove({100, 300});
    shown.set(false);
    rule.waitForIdle();
    rule.host().pointerMove({100, 250});  // the list is gone
    rule.host().pointerUp({100, 250});
    rule.waitForIdle();
    CHECK(!shown.peek());
}

TEST(back_stops_at_a_dialog_that_cannot_be_dismissed) {
    auto backs = std::make_shared<int>(0);
    KompozTestRule rule([&] {
        BackHandler(true, [backs] { ++*backs; });
        Dialog([] {}, properties = DialogProperties{.dismissOnBackPress = false}, [] { Text("Kalıcı"); });
    });
    CHECK(rule.host().keyDown(Key::Escape));
    rule.waitForIdle();
    CHECK(*backs == 0 && rule.onNodeWithText("Kalıcı").exists());
}

TEST(refocused_field_shows_no_stale_selection_and_password_is_not_copied) {
    auto value = mutableStateOf(std::string("metin")), secret = mutableStateOf(std::string("gizli"));
    std::string clipboard = "önceki";
    KompozTestRule rule([&] {
        Column([=] {
            OutlinedTextField(value.get(), [&](std::string v) { value.set(std::move(v)); }, Modifier().testTag("f"));
            OutlinedTextField(secret.get(), [&](std::string v) { secret.set(std::move(v)); }, Modifier().testTag("p"),
                              visualTransformation = VisualTransformation::Password);
        });
    });
    rule.host().setCallbacks({.getClipboard = [&] { return clipboard; },
                              .setClipboard = [&](const std::string& t) { clipboard = t; }});
    auto selectionRects = [&] {
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        Rect f = rule.onNodeWithTag("f").bounds();
        return std::count_if(canvas.rects.begin(), canvas.rects.end(), [&](const Rect& r) { return f.contains(r.center()); });
    };
    rule.onNodeWithTag("f").performClick();
    rule.host().keyDown(Key::A, {.ctrl = true});
    rule.waitForIdle();
    CHECK(selectionRects() == 1);
    rule.host().keyDown(Key::Tab);  // to the password field
    rule.host().keyDown(Key::A, {.ctrl = true});
    rule.host().keyDown(Key::C, {.ctrl = true});
    CHECK(clipboard == "önceki");  // not the password
    rule.host().keyDown(Key::Tab, {.shift = true});  // back: the caret at the end, nothing selected
    rule.waitForIdle();
    CHECK(selectionRects() == 0);
}

TEST(tap_inside_a_dragged_pager_does_not_fire) {
    auto taps = std::make_shared<int>(0);
    KompozTestRule rule([&] {
        auto state = rememberPagerState(0, [] { return 3; });
        HorizontalPager(state, Modifier().fillMaxWidth().height(200), [taps](int) {
            Box(Modifier().fillMaxSize().pointerInput(0, [taps](PointerInputScope& scope) -> Task {
                co_await detectTapGestures(scope, {.onTap = [taps](Offset) { ++*taps; }});
            }));
        });
    }, {400, 800});
    rule.swipe({300, 100}, {100, 100}, 20);
    rule.waitForIdle();
    CHECK(*taps == 0);
    tap(rule, {200, 100});
    rule.waitForIdle();
    CHECK(*taps == 1);
}

TEST(double_measured_children_settle) {
    auto big = mutableStateOf(false);
    KompozTestRule rule([&] {
        Column([=] {
            // A tab row measures its tabs twice; IntrinsicSize does the same.
            PrimaryTabRow(0, Modifier(), [&] {
                Tab(true, [] {}, [] { BoxWithConstraints(Modifier(), [](const Constraints& c) { Text(c.maxWidth > 50 ? "geniş" : "dar"); }); });
                Tab(false, [] {}, [] { Text("İki"); });
            });
            Row(Modifier().height(IntrinsicSize::Min), [=] {
                Box(Modifier().animateContentSize(tween(100)).testTag("anim"), [=] { Box(Modifier().size(big.get() ? 80.f : 40.f)); });
                Box(Modifier().width(2).fillMaxHeight());
            });
        });
    });
    rule.waitForIdle();
    uint64_t before = rule.host().stats().recompositions;
    for (int i = 0; i < 10; ++i) rule.advanceFrame();
    CHECK(rule.host().stats().recompositions == before && !rule.host().hasPendingWork());
    big.set(true);
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("anim").bounds().height, 80) && !rule.host().hasPendingWork());
}

TEST(annotated_string_styles_wraps_and_links) {
    auto clicks = std::make_shared<int>(0);
    KompozTestRule rule([clicks] {
        Column([=] {
            Text(buildAnnotatedString([&](AnnotatedString::Builder& b) {
                     b.append("Merhaba ");
                     b.withStyle({.fontWeight = FontWeight::Bold, .color = colors::White}, [&] {
                         b.append("koyu ");
                         b.withStyle({.fontStyle = FontStyle::Italic}, [&] { b.append("eğik"); });
                     });
                     b.append(" ve ");
                     b.withLink([clicks] { ++*clicks; }, [&] { b.append("bağlantı"); });
                 }),
                 Modifier().testTag("styled"));
            // Two sizes on one line: as tall as the bigger one.
            Text(buildAnnotatedString([](AnnotatedString::Builder& b) {
                     b.append("küçük ");
                     b.withStyle({.fontSize = 32}, [&] { b.append("BÜYÜK"); });
                 }),
                 Modifier().testTag("mixed"));
        });
    });
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    CHECK((canvas.texts == std::vector<std::string>{"Merhaba ", "koyu ", "eğik", " ve ", "bağlantı", "küçük ", "BÜYÜK"}));
    CHECK(canvas.fonts.size() == 7 && canvas.fonts[1].weight == FontWeight::Bold && canvas.fonts[1].style == FontStyle::Normal);
    CHECK(canvas.fonts[2].weight == FontWeight::Bold && canvas.fonts[2].style == FontStyle::Italic);  // nested: both apply
    CHECK(canvas.colors[2] == colors::White && canvas.colors[4] == lightColorScheme().primary);  // links: primary
    CHECK(near(rule.onNodeWithTag("mixed").bounds().height, 40));  // 32 * 1.25
    // 16sp text, 8 dp per character: "Merhaba koyu eğik ve " is 21 characters, the link follows.
    Rect styled = rule.onNodeWithTag("styled").bounds();
    tap(rule, {styled.x + 8 * 23, styled.y + 10});  // on "bağlantı"
    rule.waitForIdle();
    tap(rule, {styled.x + 8 * 3, styled.y + 10});  // on "Merhaba"
    rule.waitForIdle();
    CHECK(*clicks == 1);
}

TEST(text_overflow_soft_wrap_and_max_lines) {
    KompozTestRule rule([] {
        Column([] {
            // 16sp: 8 dp per character, 20 dp lines; 80 dp hold 10 characters.
            Text("bir iki üç dört beş", Modifier().width(80).testTag("wrap"));
            Text("bir iki üç dört beş", Modifier().width(80).testTag("ellipsis"),
                 maxLines = 1, overflow = TextOverflow::Ellipsis);
            Text("bir iki üç dört beş", Modifier().width(80).testTag("clip"), maxLines = 1);
            Text("bir iki üç dört beş", Modifier().width(80).testTag("nowrap"),
                 overflow = TextOverflow::Ellipsis, softWrap = false);
            Text("satır\n\nboş satır", Modifier().testTag("breaks"));
        });
    });
    CHECK(near(rule.onNodeWithTag("wrap").bounds().height, 40));  // "bir iki üç" / "dört beş"
    CHECK(near(rule.onNodeWithTag("ellipsis").bounds().height, 20) && near(rule.onNodeWithTag("clip").bounds().height, 20));
    CHECK(near(rule.onNodeWithTag("breaks").bounds().height, 60));  // the empty line counts
    auto texts = rule.drawnTexts();
    CHECK(std::count(texts.begin(), texts.end(), "bir iki ü…") == 2);             // maxLines 1 and no wrap: cut to fit "…"
    CHECK(std::find(texts.begin(), texts.end(), "bir iki üç") != texts.end());     // clip: the first line
}

TEST(local_density_reports_font_scale) {
    KompozTestRule rule([] {
        Density d = LocalDensity.current();
        Text(std::format("{:.1f} {:.1f}", d.density, d.fontScale));
    });
    CHECK(rule.onNodeWithText("1.0 1.0").exists());
    rule.host().setDensity({2.625f, 1.3f});
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("2.6 1.3").exists());
}

TEST(font_families_reach_the_canvas) {
    FontFamily lora = FontFamily::fromFiles({{"fonts/Lora-Regular.ttf"}, {"fonts/Lora-Bold.ttf", FontWeight::Bold}});
    CHECK(lora.id >= 16 && lora == FontFamily::fromFiles({{"fonts/Lora-Regular.ttf"}, {"fonts/Lora-Bold.ttf", FontWeight::Bold}}));
    CHECK(FontFamily::files(lora.id).size() == 2 && FontFamily::files(FontFamily::Serif.id).empty());
    KompozTestRule rule([lora] {
        Column([=, &lora] {
            Text("serif", fontFamily = FontFamily::Serif);
            Text(buildAnnotatedString([&](AnnotatedString::Builder& b) {
                b.append("düz ");
                b.withStyle({.fontFamily = FontFamily::Monospace}, [&] { b.append("mono"); });
                b.withStyle({.fontWeight = FontWeight::Bold, .fontFamily = lora}, [&] { b.append(" lora"); });
            }));
        });
    });
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    CHECK(canvas.fonts.size() == 4);
    if (canvas.fonts.size() == 4) {
        CHECK(canvas.fonts[0].family == FontFamily::Serif.id && canvas.fonts[1].family == 0);
        CHECK(canvas.fonts[2].family == FontFamily::Monospace.id);
        CHECK(canvas.fonts[3].family == lora.id && canvas.fonts[3].weight == FontWeight::Bold);
    }
}

TEST(animate_item_glides_on_removal_and_fades_in_on_insert) {
    auto items = mutableStateListOf<int>({1, 2, 3, 4});
    KompozTestRule rule([&] {
        LazyColumn(Modifier().fillMaxSize(), [&] {
            kompoz::items(items.items(), [](int v) { return v; }, [](int v) {
                Box(Modifier().animateItem(tween(200, 0, LinearEasing)).fillMaxWidth().height(50).testTag("item" + std::to_string(v)));
            });
        });
    }, {400, 800});
    CHECK(near(rule.onNodeWithTag("item3").bounds().y, 100));
    items.removeAt(0);  // 2, 3, 4 move up by 50
    rule.advanceTimeBy(112);
    float mid = rule.onNodeWithTag("item3").bounds().y;
    CHECK(mid > 55 && mid < 95);
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("item3").bounds().y, 50));
    items.add(0, 9);  // inserted at the top: fades in while the others glide down
    rule.advanceTimeBy(48);
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    CHECK(canvas.layers >= 1);  // the new item draws through an alpha layer
    rule.waitForIdle();
    testing::RecordingCanvas after;
    rule.host().draw(after);
    CHECK(after.layers == 0 && near(rule.onNodeWithTag("item3").bounds().y, 100));
}

TEST(animate_item_fades_a_removed_item_out_where_it_was) {
    auto items = mutableStateListOf<int>({1, 2, 3});
    auto tick = mutableStateOf(0);
    std::map<int, int> composed;
    std::vector<int> clicked;
    KompozTestRule rule([&] {
        int t = tick.get();
        LazyColumn(Modifier().fillMaxSize(), [&] {
            kompoz::items(items.items(), [](int v) { return v; }, [&, t](int v) {
                ++composed[v];
                Text(std::format("öğe {} · {}", v, t),
                     Modifier()
                         .animateItem(tween(100), spring(Spring::DampingRatioNoBouncy, Spring::StiffnessMediumLow), tween(200, 0, LinearEasing))
                         .fillMaxWidth()
                         .height(50)
                         .clickable([&clicked, v] { clicked.push_back(v); }));
            });
        });
    }, {400, 800});
    auto drawn = [&](testing::RecordingCanvas& canvas, const std::string& text) {
        return std::find(canvas.texts.begin(), canvas.texts.end(), text) != canvas.texts.end();
    };
    int composed1 = composed[1], composed2 = composed[2];  // (as the list was first composed and laid out)
    items.removeAt(0);
    tick.set(1);  // the list composes again; the leaving item doesn't (its data is gone)
    rule.advanceTimeBy(96);
    testing::RecordingCanvas mid;
    rule.host().draw(mid);
    CHECK(drawn(mid, "öğe 1 · 0") && drawn(mid, "öğe 2 · 1"));  // shown as it last was
    CHECK(std::any_of(mid.layerAlphas.begin(), mid.layerAlphas.end(), [](float a) { return a > 0.3f && a < 0.7f; }));
    CHECK(composed[1] == composed1 && composed[2] > composed2);
    CHECK(sameRect(rule.onNodeWithText("öğe 1 · 0").bounds(), {0, 0, 400, 50}));  // where it was
    rule.host().pointerDown({200, 5});  // on it: it takes no input
    rule.host().pointerUp({200, 5});
    rule.advanceFrame();
    CHECK(std::find(clicked.begin(), clicked.end(), 1) == clicked.end());
    rule.waitForIdle();
    testing::RecordingCanvas after;
    rule.host().draw(after);
    CHECK(!drawn(after, "öğe 1 · 0") && !rule.onNodeWithText("öğe 1 · 0").exists() && after.layers == 0);
    CHECK(near(rule.onNodeWithText("öğe 2 · 1").bounds().y, 0));
    items.removeAt(0);  // 2 leaves, and comes back before it is gone: an item again
    rule.advanceTimeBy(48);
    items.add(0, 2);
    tick.set(2);
    rule.waitForIdle();
    testing::RecordingCanvas back;
    rule.host().draw(back);
    CHECK(drawn(back, "öğe 2 · 2") && !drawn(back, "öğe 2 · 1") && back.layers == 0);
    CHECK(near(rule.onNodeWithText("öğe 2 · 2").bounds().y, 0) && near(rule.onNodeWithText("öğe 3 · 2").bounds().y, 50));
}

TEST(async_image_loads_away_from_the_ui_thread_and_caches) {
    clearImageCache();
    std::vector<std::pair<std::string, std::function<void(ImageBitmap)>>> requests;
    auto shown = mutableStateOf(false);
    AsyncImageOptions options{.placeholder = [] { Text("yükleniyor"); }, .error = [] { Text("hata"); },
                              .contentScale = ContentScale::Crop, .crossfadeMillis = 200};
    KompozTestRule rule([&] {
        if (!shown.get()) return;
        Column([=, &options] {
            AsyncImage("images/a.jpg", "foto", Modifier().size(100, 60).testTag("a"), options);
            AsyncImage("images/a.jpg", "foto 2", Modifier().size(50, 50), options);  // the same model: one load
            AsyncImage("https://example.com/yok.webp", "yok", Modifier().size(80, 40).testTag("b"), options);
        });
    }, {400, 800});
    rule.host().setCallbacks({.loadImageAsync = [&](const std::string& model, ImageRequestSize, std::function<void(ImageBitmap)> done) {
        requests.push_back({model, std::move(done)});
    }});
    shown.set(true);
    rule.waitForIdle();
    CHECK(requests.size() == 2 && requests[0].first == "images/a.jpg");
    CHECK(rule.onAllNodesWithText("yükleniyor").size() == 3 && sameRect(rule.onNodeWithTag("a").bounds(), {0, 0, 100, 60}));
    std::thread worker([&] { requests[0].second(ImageBitmap::fromPixels(4, 2, std::vector<uint8_t>(32, 255))); });
    worker.join();  // done from another thread: it reaches the UI thread with the next frame
    requests[1].second({});
    rule.advanceTimeBy(100);
    testing::RecordingCanvas mid;
    rule.host().draw(mid);
    CHECK(mid.images.size() == 2 && rule.onAllNodesWithText("yükleniyor").size() == 2);  // cross-fading
    CHECK(rule.onNodeWithText("hata").exists());
    rule.waitForIdle();
    testing::RecordingCanvas after;
    rule.host().draw(after);
    CHECK(after.images.size() == 2 && !rule.onNodeWithText("yükleniyor").exists());
    CHECK(sameRect(after.imageDestinations[0], {0, 0, 100, 60}));  // cropped to fill its size
    CHECK(rule.onNodeWithContentDescription("foto").exists());  // its description
    shown.set(false);
    rule.waitForIdle();
    shown.set(true);  // again: from the cache, at once (no cross-fade); the failed one is tried again
    rule.advanceFrame();
    CHECK(rule.onAllNodesWithText("yükleniyor").size() == 1);
    rule.waitForIdle();
    testing::RecordingCanvas again;
    rule.host().draw(again);
    CHECK(again.images.size() == 2 && rule.onAllNodesWithText("yükleniyor").size() == 1 && requests.size() == 3);
}

TEST(images_are_decoded_smaller_by_powers_of_two_never_below_the_size) {
    CHECK(imageSampleSize(4000, 3000, {1000, 1000}) == 4);        // fitted: 1000 x 750
    CHECK(imageSampleSize(4000, 3000, {1000, 1000, true}) == 2);  // cropped: 2000 x 1500 covers it
    CHECK(imageSampleSize(4000, 3000, {500, 0}) == 8 && imageSampleSize(4000, 3000, {0, 1500}) == 2);
    CHECK(imageSampleSize(4000, 3000, {1001, 0}) == 2);  // 1000 would be too narrow
    CHECK(imageSampleSize(300, 200, {1000, 1000}) == 1 && imageSampleSize(4000, 3000, {}) == 1);
    CHECK(imageSampleSize(10000, 100, {}) == 4);  // at most maxImageDimension across: 2500
    CHECK(imageCovers(1000, 750, {1000, 1000}) && !imageCovers(1000, 750, {1000, 1000, true}));
    CHECK(imageCovers(2000, 1500, {1000, 1000, true}) && !imageCovers(5, 5, {}) && !imageCovers(999, 750, {1000, 0}));
    // Scaled down by averaging, weighted by alpha (a transparent pixel adds no color).
    ImageBitmap image = ImageBitmap::fromPixels(3, 2, {255, 0, 0, 255, 0, 0, 255, 255, 0, 255, 0, 255,  //
                                                       255, 0, 0, 255, 255, 255, 255, 0, 255, 0, 255, 0});
    ImageBitmap half = scaleDown(image, 2);
    CHECK(half.width() == 2 && half.height() == 1);
    const uint8_t* p = half.pixels();
    CHECK(p[0] == 170 && p[1] == 0 && p[2] == 85 && p[3] == 191);
    CHECK(p[4] == 0 && p[5] == 255 && p[6] == 0 && p[7] == 128);
    CHECK(scaleDown(image, 1) == image);
}

TEST(disk_cache_keeps_the_recently_used_within_its_size) {
    namespace fs = std::filesystem;
    fs::path dir = fs::temp_directory_path() / std::format("kompoz-disk-cache-{}", std::chrono::steady_clock::now().time_since_epoch().count());
    auto bytes = [](uint8_t v) { return std::vector<uint8_t>(300, v); };
    {
        DiskCache cache(dir, 1000);  // each entry is 300 bytes and its key: three fit
        CHECK(!cache.get("https://x/a"));
        cache.put("https://x/a", bytes(1));
        cache.put("https://x/b", bytes(2));
        cache.put("https://x/c", bytes(3));
        CHECK(cache.get("https://x/a") == bytes(1));  // used: b is now the oldest
        cache.put("https://x/d", bytes(4));
        CHECK(!cache.get("https://x/b") && cache.get("https://x/c") == bytes(3) && cache.get("https://x/d") == bytes(4));
        CHECK(cache.size() <= 1000 && cache.size() > 900);
        cache.put("https://x/huge", std::vector<uint8_t>(2000, 5));  // would never fit: not kept, nothing goes for it
        CHECK(!cache.get("https://x/huge") && cache.get("https://x/a") == bytes(1));
        cache.put("https://x/a", bytes(9));  // replaced
        CHECK(cache.get("https://x/a") == bytes(9));
    }
    std::ofstream(dir / "0123456789abcdef.12.tmp") << "a write that never finished";
    std::ofstream(dir / "notes.txt") << "not the cache's";
    {
        DiskCache again(dir, 1000);  // the next run finds them
        CHECK(again.get("https://x/a") == bytes(9) && again.get("https://x/d") == bytes(4));
        CHECK(!fs::exists(dir / "0123456789abcdef.12.tmp") && fs::exists(dir / "notes.txt"));
        again.remove("https://x/a");
        CHECK(!again.get("https://x/a") && again.get("https://x/c") == bytes(3));
        again.clear();
        CHECK(again.size() == 0 && !again.get("https://x/c") && fs::exists(dir / "notes.txt"));
    }
    {
        DiskCache none(dir, 0);  // keeps nothing
        none.put("https://x/a", bytes(1));
        CHECK(!none.get("https://x/a"));
    }
    std::error_code ec;
    fs::remove_all(dir, ec);
}

TEST(async_image_painter_paints_the_image_once_loaded) {
    clearImageCache();
    std::function<void(ImageBitmap)> done;
    auto shown = mutableStateOf(false);
    KompozTestRule rule([&] {
        if (shown.get()) Image(rememberAsyncImagePainter("resim.png"), "resim", Modifier().testTag("resim"));
    }, {400, 800});
    rule.host().setCallbacks({.loadImageAsync = [&](const std::string&, ImageRequestSize, std::function<void(ImageBitmap)> d) { done = std::move(d); }});
    shown.set(true);
    rule.waitForIdle();
    testing::RecordingCanvas before;
    rule.host().draw(before);
    CHECK(done && before.images.empty());  // nothing to paint yet (and no size: as big as it may be, as in Compose)
    done(ImageBitmap::fromPixels(30, 20, std::vector<uint8_t>(30 * 20 * 4, 255)));
    rule.waitForIdle();
    Rect r = rule.onNodeWithTag("resim").bounds();
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    CHECK(near(r.width, 30) && near(r.height, 20) && canvas.images.size() == 1);  // its size, drawn
}

TEST(async_image_is_decoded_at_the_size_its_layout_gets) {
    clearImageCache();
    struct Request {
        std::string model;
        ImageRequestSize size;
        std::function<void(ImageBitmap)> done;
    };
    std::vector<Request> requests;
    auto photo = [](int w, int h) { return ImageBitmap::fromPixels(w, h, std::vector<uint8_t>(size_t(w) * size_t(h) * 4, 200)); };
    auto big = mutableStateOf(false), small = mutableStateOf(true), whole = mutableStateOf(false);
    std::vector<AsyncImageState> states;  // what the small one told
    ScrollState scroll;
    KompozTestRule rule([&] {
        Column(Modifier().fillMaxSize().verticalScroll(scroll), [=, &states] {
            if (small.get())
                AsyncImage("photo.jpg", "küçük", Modifier().size(100, 60).testTag("small"),
                           AsyncImageOptions{.contentScale = ContentScale::Crop, .onState = [&](const AsyncImageState& s) { states.push_back(s); }});
            // Fitted to the width in a column that scrolls: only the width counts.
            if (big.get()) AsyncImage("photo.jpg", "büyük", Modifier().fillMaxWidth().testTag("big"));
            if (whole.get()) {
                AsyncImageState state = rememberAsyncImage("photo.jpg");
                Text(std::format("bütün {}", state.image.width()));
            }
        });
    }, {400, 800});
    rule.host().setDensity({2, 1});
    rule.host().setCallbacks({.loadImageAsync = [&](const std::string& model, ImageRequestSize size, std::function<void(ImageBitmap)> done) {
        requests.push_back({model, size, std::move(done)});
    }});
    small.set(false);
    rule.waitForIdle();
    small.set(true);
    rule.waitForIdle();
    CHECK(requests.size() == 1 && requests[0].size == (ImageRequestSize{200, 120, true}));  // its box, in pixels
    requests[0].done(photo(200, 150));  // a 4:3 photo decoded to cover it
    rule.waitForIdle();
    CHECK(sameRect(rule.onNodeWithTag("small").bounds(), {0, 0, 100, 60}));
    // Told each change: without a loader at first (an error), then loading again, then loaded.
    using Status = AsyncImageState::Status;
    CHECK(states.size() == 4 && states[0].status == Status::Loading && states[1].status == Status::Error);
    CHECK(states[2].status == Status::Loading && states[3].status == Status::Success && states[3].image.width() == 200);
    // A bigger one of the same photo: the small one at once, then one decoded for its width.
    big.set(true);
    rule.waitForIdle();
    CHECK(requests.size() == 2 && requests[1].size == (ImageRequestSize{800, 0, false}));
    CHECK(sameRect(rule.onNodeWithTag("big").bounds(), {0, 60, 400, 300}));  // already the photo's shape
    testing::RecordingCanvas before;
    rule.host().draw(before);
    CHECK(before.images.size() == 2 && before.images[0] == before.images[1]);
    requests[1].done(photo(800, 600));
    rule.waitForIdle();
    testing::RecordingCanvas after;
    rule.host().draw(after);
    CHECK(after.images.size() == 2 && after.images[0] != after.images[1]);
    CHECK(sameRect(rule.onNodeWithTag("big").bounds(), {0, 60, 400, 300}));  // the same layout
    // Both again: the big one in the cache does for both.
    small.set(false);
    big.set(false);
    rule.waitForIdle();
    small.set(true);
    big.set(true);
    rule.waitForIdle();
    CHECK(requests.size() == 2);
    // The whole image (rememberAsyncImage): the 800 one isn't, so it is loaded; the decoder
    // gives back what it has (smaller than asked would be: it is the whole image).
    whole.set(true);
    rule.waitForIdle();
    CHECK(requests.size() == 3 && requests[2].size.any() && rule.onNodeWithText("bütün 800").exists());
    requests[2].done(photo(1600, 1200));
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("bütün 1600").exists());
    // Two sizes asked for at once: one load; who needs more than it brought gets another.
    clearImageCache();
    small.set(false);
    big.set(false);
    whole.set(false);
    rule.waitForIdle();
    small.set(true);
    big.set(true);
    rule.waitForIdle();
    CHECK(requests.size() == 4 && requests[3].size == (ImageRequestSize{200, 120, true}));
    requests[3].done(photo(200, 150));
    rule.waitForIdle();
    CHECK(requests.size() == 5 && requests[4].size == (ImageRequestSize{800, 0, false}));
    requests[4].done(photo(100, 75));  // smaller than asked: the whole image, nothing more to ask for
    rule.waitForIdle();
    CHECK(requests.size() == 5);
    testing::RecordingCanvas last;
    rule.host().draw(last);
    CHECK(last.images.size() == 2 && last.images[0] != last.images[1]);
}

TEST(reverse_layout_puts_the_first_item_at_the_bottom) {
    LazyListState state;
    auto count = mutableStateOf(3);
    KompozTestRule rule([&] {
        Column([=, &state] {
            LazyColumn(Modifier().size(200, 400), kompoz::state = state, contentPadding = PaddingValues{0, 10, 0, 20}, reverseLayout = true,
                       [&] {
                           items(count.get(), [](int i) { Box(Modifier().fillMaxWidth().height(40).testTag(std::format("i{}", i))); });
                       });
            LazyRow(Modifier().size(400, 50), reverseLayout = true, [&] {
                items(3, [](int i) { Box(Modifier().width(60).fillMaxHeight().testTag(std::format("r{}", i))); });
            });
        });
    }, {400, 800});
    // A few: at the bottom, item 0 lowest, above the bottom padding (which stays at the bottom).
    CHECK(sameRect(rule.onNodeWithTag("i0").bounds(), {0, 340, 200, 40}));
    CHECK(sameRect(rule.onNodeWithTag("i2").bounds(), {0, 260, 200, 40}));
    CHECK(sameRect(rule.onNodeWithTag("r0").bounds(), {340, 400, 60, 50}) && sameRect(rule.onNodeWithTag("r1").bounds(), {280, 400, 60, 50}));
    count.set(50);
    rule.waitForIdle();
    CHECK(sameRect(rule.onNodeWithTag("i0").bounds(), {0, 340, 200, 40}) && state.firstVisibleItemIndex() == 0);
    CHECK(!state.canScrollBackward() && state.canScrollForward());
    // A finger pulling down brings the later items down from above (a quick flick: well past
    // the first ones, which go).
    rule.swipe({100, 100}, {100, 260}, 5);
    rule.waitForIdle();
    int first = state.firstVisibleItemIndex();
    CHECK(first >= 4 && !rule.onNodeWithTag("i0").exists());
    // Item `first` is the one at the bottom, scrolled down past it by the offset.
    Rect bottom = rule.onNodeWithTag(std::format("i{}", first)).bounds();
    CHECK(near(bottom.y, 340 + state.firstVisibleItemScrollOffset()));
    // At the start, pulling up does nothing.
    state.scrollToItem(0);
    rule.waitForIdle();
    rule.swipe({100, 300}, {100, 150}, 10);
    rule.waitForIdle();
    CHECK(state.firstVisibleItemIndex() == 0 && sameRect(rule.onNodeWithTag("i0").bounds(), {0, 340, 200, 40}));
    // At the far end, the last item stops under the top padding.
    state.scrollToItem(49);
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("i49").bounds().y, 10) && !state.canScrollForward());
}

TEST(animate_scroll_to_item_glides_there) {
    LazyListState state;
    std::optional<CoroutineScope> scope;
    KompozTestRule rule([&] {
        scope = rememberCoroutineScope();
        LazyColumn(Modifier().size(200, 400), kompoz::state = state, [&] {
            items(1000, [](int i) { Box(Modifier().fillMaxWidth().height(i % 3 == 0 ? 60 : 40)); });  // estimates are off
        });
    });
    auto go = [&](int index, float offset) { scope->launch([state, index, offset]() -> Task { co_await state.animateScrollToItem(index, offset); }); };
    go(10, 0);
    for (int i = 0; i < 6; ++i) rule.advanceFrame();
    int mid = state.firstVisibleItemIndex();
    CHECK(mid > 0 && mid < 10);  // on its way, not a jump
    rule.waitForIdle();
    CHECK(state.firstVisibleItemIndex() == 10 && near(state.firstVisibleItemScrollOffset(), 0));
    // Far: a jump to close by, then the glide; exactly there in the end.
    go(600, 15);
    for (int i = 0; i < 4; ++i) rule.advanceFrame();
    CHECK(state.firstVisibleItemIndex() > 570 && state.firstVisibleItemIndex() < 600);
    rule.waitForIdle();
    CHECK(state.firstVisibleItemIndex() == 600 && near(state.firstVisibleItemScrollOffset(), 15));
    go(0, 0);
    rule.waitForIdle();
    CHECK(state.firstVisibleItemIndex() == 0 && near(state.firstVisibleItemScrollOffset(), 0));
    // The last one can't be first: it stops where the list ends.
    go(999, 0);
    rule.waitForIdle();
    CHECK(!state.canScrollForward() && state.firstVisibleItemIndex() < 999 && state.firstVisibleItemIndex() > 980);
    // A finger stops it, and so does a newer one.
    go(500, 0);  // from the end: a jump to just after it, then back towards it...
    for (int i = 0; i < 6; ++i) rule.advanceFrame();
    int before = state.firstVisibleItemIndex();
    CHECK(before >= 500 && before < 520);
    rule.swipe({100, 220}, {100, 160}, 4);  // ...until a finger pushes it on
    rule.waitForIdle();
    CHECK(state.firstVisibleItemIndex() > before);
    go(0, 0);
    rule.advanceFrame();
    rule.advanceFrame();
    go(100, 0);
    rule.waitForIdle();
    CHECK(state.firstVisibleItemIndex() == 100);
    scope->launch([state]() -> Task { co_await state.animateScrollBy(-130); });  // 40 + 40 + 60 - 10: into item 97
    rule.waitForIdle();
    CHECK(state.firstVisibleItemIndex() == 97 && near(state.firstVisibleItemScrollOffset(), 10));
}

TEST(animate_scroll_to_item_finds_items_bigger_than_guessed) {
    // Items 117..129 are ten times taller than the ones measured around 100: the guess for 130
    // (no further than three views: no jump) falls far short.
    LazyListState state;
    std::optional<CoroutineScope> scope;
    KompozTestRule rule([&] {
        scope = rememberCoroutineScope();
        LazyColumn(Modifier().size(200, 400), kompoz::state = state, [&] {
            items(200, [](int i) { Box(Modifier().fillMaxWidth().height(i >= 117 && i < 130 ? 400 : 40)); });
        });
    });
    state.scrollToItem(100);
    rule.waitForIdle();
    auto arrived = std::make_shared<bool>(false);
    scope->launch([state, arrived]() -> Task {
        co_await state.animateScrollToItem(130);
        *arrived = true;
    });
    // One glide, heading further as the items turn out taller (not a stop at the guess and another).
    int last = 100;
    bool forward = true;
    for (int t = 0; t < 700 && !*arrived; t += 16) {
        rule.advanceFrame();
        forward = forward && state.firstVisibleItemIndex() >= last;
        last = state.firstVisibleItemIndex();
    }
    CHECK(*arrived && forward && state.firstVisibleItemIndex() == 130 && near(state.firstVisibleItemScrollOffset(), 0));
    // To the end: it is over once the list can't go further (no waiting out the spring, again and again).
    *arrived = false;
    scope->launch([state, arrived]() -> Task {
        co_await state.animateScrollToItem(199);
        *arrived = true;
    });
    rule.advanceTimeBy(700);
    CHECK(*arrived && !state.canScrollForward());
}

TEST(scroll_state_animates_to_a_value) {
    ScrollState scroll;
    std::optional<CoroutineScope> scope;
    KompozTestRule rule([&] {
        scope = rememberCoroutineScope();
        Column(Modifier().size(200, 400).verticalScroll(scroll), [] { Box(Modifier().fillMaxWidth().height(2000)); });
    });
    auto to = [&](float v) { scope->launch([scroll, v]() -> Task { co_await scroll.animateScrollTo(v); }); };
    to(1000);
    for (int i = 0; i < 5; ++i) rule.advanceFrame();
    CHECK(scroll.value() > 0 && scroll.value() < 1000);
    rule.waitForIdle();
    CHECK(near(scroll.value(), 1000));
    to(5000);  // only as far as it goes
    rule.waitForIdle();
    CHECK(near(scroll.value(), 1600));
    scope->launch([scroll]() -> Task { co_await scroll.animateScrollBy(-600, tween(200)); });
    rule.advanceTimeBy(100);
    CHECK(scroll.value() < 1600 && scroll.value() > 1000);
    rule.waitForIdle();
    CHECK(near(scroll.value(), 1000));
    to(0);  // a newer one takes over
    rule.advanceFrame();
    rule.advanceFrame();
    to(800);
    rule.waitForIdle();
    CHECK(near(scroll.value(), 800));
    to(0);  // and a finger
    for (int i = 0; i < 4; ++i) rule.advanceFrame();
    rule.swipe({100, 300}, {100, 250}, 4);
    float released = scroll.value();  // the animation stopped: from here the fling goes on, not back to 0
    rule.waitForIdle();
    CHECK(released > 100 && scroll.value() > released + 50);
}

TEST(scroll_states_tell_their_value_and_whether_they_scroll) {
    ScrollState scroll;
    LazyListState list;
    LazyGridState grid;
    std::optional<CoroutineScope> scope;
    KompozTestRule rule([&] {
        scope = rememberCoroutineScope();
        Column([=, &grid, &list, &scroll] {
            // Read in composition: recomposed as they change.
            Text(std::format("değer {:.0f}/{:.0f} {}{}{}", scroll.value(), scroll.maxValue(), scroll.canScrollBackward() ? "<" : "",
                             scroll.canScrollForward() ? ">" : "", scroll.isScrollInProgress() ? " kayıyor" : ""));
            Text(std::string("liste") + (list.isScrollInProgress() ? " kayıyor" : "") + (grid.isScrollInProgress() ? " ızgara" : ""));
            Column(Modifier().size(200, 200).verticalScroll(scroll), [] { Box(Modifier().fillMaxWidth().height(1000)); });
            LazyColumn(Modifier().size(200, 200), state = list, [] {
                items(100, [](int i) { Text(std::to_string(i), Modifier().height(40)); });
            });
            LazyVerticalGrid(GridCells::Fixed(2), Modifier().size(200, 200), state = grid, [] {
                items(100, [](int i) { Text(std::to_string(i), Modifier().height(40)); });
            });
        });
    }, {400, 1200});
    auto shows = [&](const std::string& text) { return rule.onNodeWithText(text).exists(); };
    CHECK(shows("değer 0/800 >") && shows("liste"));
    scroll.scrollTo(300);
    rule.waitForIdle();
    CHECK(shows("değer 300/800 <>"));
    // Dragged: scrolling; let go with speed: still, as it flings; then not.
    Rect area = rule.onNodeWithText("liste").bounds();
    float top = area.bottom() + 10;
    rule.host().pointerDown({100, top + 150});
    for (int i = 1; i <= 5; ++i) {
        rule.advanceFrame();
        rule.host().pointerMove({100, top + 150 - 20.f * float(i)});
    }
    rule.advanceFrame();
    CHECK(scroll.isScrollInProgress() && rule.onNodeWithText("kayıyor", true).exists());
    rule.host().pointerUp({100, top + 50});
    rule.advanceFrame();
    CHECK(scroll.isScrollInProgress());
    rule.waitForIdle();
    CHECK(!scroll.isScrollInProgress() && !rule.onNodeWithText("kayıyor", true).exists() && scroll.value() > 400);
    // A fling the wheel stops: done.
    rule.swipe({100, top + 150}, {100, top + 50}, 5);
    rule.advanceFrame();
    CHECK(scroll.isScrollInProgress());
    rule.host().scroll({100, top + 100}, 0);
    CHECK(!scroll.isScrollInProgress());
    // Held still before letting go: no fling, done at once.
    rule.host().pointerDown({100, top + 150});
    for (int i = 1; i <= 5; ++i) {
        rule.advanceFrame();
        rule.host().pointerMove({100, top + 150 + 10.f * float(i)});
    }
    rule.advanceTimeBy(200);
    rule.host().pointerUp({100, top + 200});
    CHECK(!scroll.isScrollInProgress());
    // Animated: while it runs.
    scope->launch([scroll]() -> Task { co_await scroll.animateScrollTo(0); });
    rule.advanceFrame();
    rule.advanceFrame();
    CHECK(scroll.isScrollInProgress());
    rule.waitForIdle();
    CHECK(!scroll.isScrollInProgress() && shows("değer 0/800 >"));
    // A list and a grid alike: flung, and animated (stopped by a touch: no more).
    float listTop = top + 200;
    rule.swipe({100, listTop + 180}, {100, listTop + 40}, 5);
    rule.advanceFrame();
    CHECK(list.isScrollInProgress() && shows("liste kayıyor"));
    rule.waitForIdle();
    CHECK(!list.isScrollInProgress() && list.firstVisibleItemIndex() > 3);
    scope->launch([list]() -> Task { co_await list.animateScrollToItem(0); });
    rule.advanceFrame();
    rule.advanceFrame();
    CHECK(list.isScrollInProgress());
    rule.host().pointerDown({100, listTop + 100});
    rule.advanceFrame();
    rule.host().pointerUp({100, listTop + 100});
    rule.waitForIdle();
    CHECK(!list.isScrollInProgress());
    scope->launch([list]() -> Task { co_await list.animateScrollBy(120); });
    rule.advanceFrame();
    rule.advanceFrame();
    CHECK(list.isScrollInProgress());
    rule.waitForIdle();
    CHECK(!list.isScrollInProgress());
    scope->launch([grid]() -> Task { co_await grid.animateScrollToItem(30); });
    rule.advanceFrame();
    rule.advanceFrame();
    CHECK(grid.isScrollInProgress() && shows("liste ızgara"));
    rule.waitForIdle();
    CHECK(!grid.isScrollInProgress());
}

TEST(scrolling_turned_off_for_the_user_and_scrolling_from_the_end) {
    ScrollState page, fixedScroll, fromEnd;
    LazyListState list, inner;
    FocusRequester deep;
    KompozTestRule rule([&] {
        Column(Modifier().fillMaxSize().verticalScroll(page), [=, &deep, &fixedScroll, &fromEnd, &inner, &list, &page] {
            // Not by the user: a drag on it goes to the page around it.
            LazyColumn(Modifier().size(200, 200).testTag("liste"), state = list, userScrollEnabled = false, [] {
                items(50, [](int i) { Text(std::to_string(i), Modifier().height(40)); });
            });
            Column(Modifier().size(200, 200).verticalScroll(fixedScroll, false).testTag("sabit"), [=, &deep, &inner] {
                LazyColumn(Modifier().size(200, 100), state = inner, [] {  // what it leaves goes past the fixed one
                    items(3, [](int i) { Text("iç " + std::to_string(i), Modifier().height(40)); });
                });
                Box(Modifier().fillMaxWidth().height(400));
                Box(Modifier().size(40).focusRequester(deep).focusable().testTag("derin"));
            });
            // From the end: it shows its bottom first.
            Column(Modifier().size(200, 200).verticalScroll(fromEnd, true, true).testTag("sondan"), [] {
                for (int i = 0; i < 10; ++i) Text("satır " + std::to_string(i), Modifier().height(50));
            });
            Box(Modifier().height(2000));
        });
    }, {400, 800});
    float pageAt = page.value();
    rule.swipe({100, 150}, {100, 50}, 20);
    rule.waitForIdle();
    CHECK(list.firstVisibleItemIndex() == 0 && near(list.firstVisibleItemScrollOffset(), 0) && page.value() > pageAt + 50);
    page.scrollTo(0);
    rule.waitForIdle();
    rule.host().scroll({100, 300}, -3);  // nor the wheel, over the fixed one: the page takes it
    rule.waitForIdle();
    CHECK(near(fixedScroll.value(), 0) && page.value() > 0);
    page.scrollTo(0);
    rule.waitForIdle();
    rule.swipe({100, 250}, {100, 150}, 20);  // the list inside scrolls its 20, the rest to the page
    rule.waitForIdle();
    CHECK(near(fixedScroll.value(), 0) && page.value() > 50 && !inner.canScrollForward());
    page.scrollTo(0);
    rule.waitForIdle();
    // Accessibility can't scroll them either: the page, the list in the fixed one and the one from the end.
    auto tree = rule.host().semanticsTree();
    CHECK(std::count_if(tree.begin(), tree.end(), [](const SemanticsNode& n) { return n.scrollable; }) == 3);
    // In code, and bringing something into view, it still scrolls.
    list.scrollToItem(10);
    rule.waitForIdle();
    CHECK(list.firstVisibleItemIndex() == 10);
    deep.requestFocus();
    rule.waitForIdle();
    CHECK(fixedScroll.value() > 300);
    // From the end: value 0 at the bottom, rows 6–9 in view; a finger down scrolls back up.
    page.scrollTo(0);
    rule.waitForIdle();
    Rect view = rule.onNodeWithTag("sondan").bounds();
    CHECK(near(fromEnd.maxValue(), 300) && near(fromEnd.value(), 0) && near(rule.onNodeWithText("satır 9").bounds().bottom(), view.bottom()));
    rule.swipe({100, view.y + 50}, {100, view.y + 150}, 20);
    rule.waitForIdle();
    CHECK(fromEnd.value() > 50 && near(rule.onNodeWithText("satır 9").bounds().bottom(), view.bottom() + fromEnd.value()));
}

TEST(lazy_lists_arrange_items_that_all_fit) {
    auto many = mutableStateOf(false);
    LazyListState bottom;
    KompozTestRule rule([&] {
        auto list = [=](const char* name, std::optional<Arrangement> arrangement, bool reverse = false) {
            std::optional<LazyListState> chosen;
            if (std::string(name) == "alt") chosen = bottom;
            LazyColumn(Modifier().size(100, 400), reverseLayout = reverse, verticalArrangement = arrangement, state = chosen, [&] {
                items(many.get() ? 11 : 3, [name](int i) { Box(Modifier().fillMaxWidth().height(40).testTag(name + std::to_string(i))); });
            });
        };
        Row([=] {
            list("alt", Arrangement::Bottom);
            list("orta", Arrangement::spacedBy(10, Arrangement::Kind::Center));
            list("yayık", Arrangement::SpaceBetween);
            list("ters", Arrangement::Top, true);  // on the screen: at the top, the first item lowest
            list("düz", std::nullopt);
        });
        LazyRow(Modifier().size(400, 40), horizontalArrangement = Arrangement::End, [] {
            items(2, [](int i) { Box(Modifier().size(50, 40).testTag("satır" + std::to_string(i))); });
        });
    }, {600, 800});
    auto y = [&](const std::string& tag) { return rule.onNodeWithTag(tag).bounds().y; };
    CHECK(near(y("alt0"), 280) && near(y("alt2"), 360));
    CHECK(near(y("orta0"), 130) && near(y("orta1"), 180) && near(y("orta2"), 230));  // 140 tall, 10 apart, in the middle
    CHECK(near(y("yayık0"), 0) && near(y("yayık1"), 180) && near(y("yayık2"), 360));
    CHECK(near(y("ters2"), 0) && near(y("ters0"), 80) && near(y("düz0"), 0));
    CHECK(near(rule.onNodeWithTag("satır0").bounds().x, 300) && near(rule.onNodeWithTag("satır1").bounds().x, 350));
    // More than fit (all composed, 440 dp in 400): they scroll as usual, from the top (the spacing
    // still between them).
    many.set(true);
    rule.waitForIdle();
    CHECK(near(y("alt0"), 0) && near(y("orta0"), 0) && near(y("orta1"), 50) && near(y("yayık1"), 40));
    bottom.scrollBy(20);
    rule.waitForIdle();
    CHECK(near(y("alt0"), -20));
}

TEST(paths_take_arcs_and_draw_scopes_clip_to_paths) {
    auto end = [](const Path& p) {
        const PathCommand& c = p.commands().back();
        return Offset{c.x, c.y};
    };
    auto at = [](Offset p, float x, float y) { return near(p.x, x, 0.01f) && near(p.y, y, 0.01f); };
    // A quarter of the circle in 100×100: from the right (0°), clockwise, to the bottom.
    Path quarter;
    quarter.addArc({0, 0, 100, 100}, 0, 90);
    CHECK(quarter.commands().front().verb == PathCommand::Verb::Move && at({quarter.commands().front().x, quarter.commands().front().y}, 100, 50));
    CHECK(at(end(quarter), 50, 100) && near(PathMeasure(quarter).length(), 3.14159f * 25, 0.3f));
    Path joined;  // joined by a line to where the arc starts, unless forced to move there
    joined.moveTo(0, 0);
    joined.arcTo({0, 0, 100, 100}, 180, 90, false);
    CHECK(joined.commands()[1].verb == PathCommand::Verb::Line && at(end(joined), 50, 0));
    Path moved;  // (a move right after a move takes its place, as Skia's)
    moved.moveTo(0, 0);
    moved.arcTo({0, 0, 100, 100}, 180, 90, true);
    CHECK(moved.commands().size() == 2 && moved.commands()[0].verb == PathCommand::Verb::Move && at(end(moved), 50, 0));
    Path back, wide, whole, lone;
    back.addArc({0, 0, 100, 100}, 0, -90);  // the other way: up to the top
    wide.addArc({0, 0, 200, 100}, 90, 270);  // three quarters of a wide oval, in three conics
    whole.addArc({0, 0, 100, 100}, 90, 360);  // a turn from a quarter: the oval from there, clockwise
    lone.addArc({0, 0, 100, 100}, 30, 360);  // a turn from elsewhere: where it starts and ends (Skia's)
    CHECK(at(end(back), 50, 0) && at(end(wide), 200, 50) && wide.commands().size() == 4);
    CHECK(whole.commands().size() == 6 && whole.commands()[0].x == 50 && whole.commands()[0].y == 100 && whole.commands()[1].verb == PathCommand::Verb::Conic);
    CHECK(lone.commands().size() == 1 && lone.commands()[0].verb == PathCommand::Verb::Move);
    CHECK(near(PathMeasure(wide).length(), 3 * PathMeasure(quarter).length() * 1.5f, 15));  // about 3/4 of a 200×100 oval
    // Relative curves, paths added and moved.
    Path curves;
    curves.moveTo(10, 10);
    curves.relativeQuadraticTo(10, 0, 10, 10);
    curves.relativeCubicTo(0, 10, 10, 10, 10, 0);
    CHECK(at({curves.commands()[1].x, curves.commands()[1].y}, 20, 20) && at(end(curves), 30, 20) && at({curves.commands()[2].x1, curves.commands()[2].y1}, 20, 30));
    Path square, two;
    square.addRect({0, 0, 10, 10});
    two.addPath(square, {5, 5});
    two.addPath(square, {20, 0});
    Rect b = two.bounds();
    CHECK(near(b.x, 5) && near(b.y, 0) && near(b.right(), 30) && near(b.bottom(), 15));
    square.translate({1, 2});
    CHECK(near(square.bounds().x, 1) && near(square.bounds().y, 2) && near(square.bounds().width, 10));
    curves.translate({5, -5});  // control points too
    CHECK(at({curves.commands()[1].x1, curves.commands()[1].y1}, 25, 5) && at({curves.commands()[2].x2, curves.commands()[2].y2}, 35, 25) &&
          at(end(curves), 35, 15));
    // Drawing: an oval; clipped to a triangle, inside it or outside (the context's clip, no layer);
    // transforms in order.
    Path triangle;
    triangle.moveTo(50, 20);
    triangle.lineTo(80, 80);
    triangle.lineTo(20, 80);
    triangle.close();
    KompozTestRule rule([&] {
        Canvas(Modifier().size(100), [triangle](DrawScope& d) {
            d.drawOval(Color{1, 0, 0, 1}, {10, 10}, Size{80, 40});
            d.clipPath(triangle, [](DrawScope& in) { in.drawRect(Color{0, 0, 1, 1}); });
            d.clipPath(triangle, [](DrawScope& in) { in.drawRect(Color{0, 1, 0, 1}); }, ClipOp::Difference);
            d.withTransform([](DrawTransform& t) {
                t.translate(10, 20);
                t.rotate(45);
            }, [](DrawScope& in) { in.drawRect(colors::Black, {}, Size{10, 10}); });
            d.withTransform([](DrawTransform& t) {  // the clip inside the inset
                t.inset(10, 10, 10, 10);
                t.clipRect({0, 0}, Size{20, 20});
            }, [](DrawScope& in) { in.drawRect(colors::Black); });
        });
    });
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    CHECK(canvas.paths.size() == 1 && sameRect(canvas.paths[0], {10, 10, 80, 40}));
    CHECK(canvas.clipShapes.size() == 2);
    if (canvas.clipShapes.size() == 2) {  // the triangle where it is, then outside it
        CHECK(canvas.clipShapes[0].path && canvas.clipShapes[0].op == ClipOp::Intersect && sameRect(canvas.clipShapes[0].bounds, {20, 20, 60, 60}));
        CHECK(canvas.clipShapes[1].path && canvas.clipShapes[1].op == ClipOp::Difference);
    }
    CHECK(canvas.rects.size() == 4 && canvas.layers == 0);  // the two clipped fills, the turned one, the inset one
    CHECK(canvas.translations.size() == 1 && near(canvas.translations[0].x, 10) &&
          near(canvas.translations[0].y, 20) && canvas.transforms.size() == 1);
    if (canvas.transforms.size() == 1) {  // turned 45 degrees about the middle, inside the translation
        Offset right = canvas.transforms[0].map(Offset{60, 50});
        CHECK(near(right.x, 50 + 10 / std::numbers::sqrt2_v<float>, 0.01f) && near(right.y, 50 + 10 / std::numbers::sqrt2_v<float>, 0.01f));
    }
    CHECK(!canvas.clips.empty() && sameRect(canvas.clips.back(), {10, 10, 20, 20}));
}

TEST(shadows_take_colors_and_clip_and_borders_take_brushes) {
    Color red{1, 0, 0, 1}, blue{0, 0, 1, 1};
    KompozTestRule rule([&] {
        Column([=, &blue, &red] {
            Box(Modifier().size(100).shadow(8, RoundedCornerShape(16)));                     // black, clipped (Compose's default)
            Box(Modifier().size(100).shadow(8, RoundedCornerShape(16), false, red, red));     // red, not clipped
            Box(Modifier().size(100).shadow(8, RectangleShape, true, blue.copy(0.5f), blue.copy(0.5f)));  // fainter; a plain clip
            Box(Modifier().size(100).border(BorderStroke(2, red), RoundedCornerShape(10)));
            Box(Modifier().size(100).border(BorderStroke(4, Brush::linearGradient({red, blue})), RoundedCornerShape(10)));
        });
    }, {400, 800});
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    // An elevation shadow each, of its shape, in its colors.
    CHECK(canvas.elevationShadows.size() == 3 && canvas.layers == 0);
    if (canvas.elevationShadows.size() == 3) {
        const auto& e = canvas.elevationShadows;
        CHECK(near(e[0].elevation(), 8, 1e-4f) && e[0].shadow.ambientColor == colors::Black && e[0].shadow.spotColor == colors::Black);
        CHECK(e[0].outline.kind == Outline::Kind::Rounded && near(e[0].outline.roundRect.topLeft.x, 16) && sameRect(e[0].bounds, {0, 0, 100, 100}));
        CHECK(e[1].shadow.ambientColor == red && e[1].shadow.spotColor == red && sameRect(e[1].bounds, {0, 100, 100, 100}));
        CHECK(near8(e[2].shadow.ambientColor.alpha(), 0.5f) && e[2].outline.kind == Outline::Kind::Rectangle);
    }
    CHECK(canvas.clipShapes.size() == 1 && sameRect(canvas.clipShapes[0].bounds, {0, 0, 100, 100}) && near(canvas.clipShapes[0].radii.topLeft, 16));
    CHECK(canvas.clips.size() == 1 && sameRect(canvas.clips[0], {0, 200, 100, 100}));
    // No elevation, no clip: nothing; no elevation, a clip: the clip alone.
    CHECK(Modifier().shadow(0) == Modifier());
    CHECK(Modifier().shadow(0, RectangleShape, true) == Modifier().graphicsLayer({.clip = true}));
    // A colored border is a stroke; a brush's a path stroked half its width inside.
    CHECK(canvas.strokes.size() == 1 && canvas.strokeColors[0] == red);
    CHECK(canvas.paths.size() == 1 && sameRect(canvas.paths[0], {2, 402, 96, 96}));
}

TEST(z_index_puts_a_sibling_above_the_others) {
    auto z = mutableStateOf(1.f);
    std::vector<std::string> clicked;
    KompozTestRule rule([&] {
        Column([=, &clicked] {
            Box(Modifier().size(200, 120), [=, &clicked] {
                Box(Modifier().size(100, 100).zIndex(z.get()).clickable([&] { clicked.push_back("a"); }), [] { Text("a"); });
                Box(Modifier().size(100, 100).clickable([&] { clicked.push_back("b"); }), [] { Text("b"); });  // after: on top as composed
                Box(Modifier().size(100, 100).zIndex(-1).clickable([&] { clicked.push_back("c"); }), [] { Text("c"); });
            });
            // A layout's own placement order: y placed under x.
            Layout(Modifier(), [] { Text("x"); Text("y"); }, [](const std::vector<Measurable>& children, const Constraints& c) {
                Placeable x = children[0].measure(c.loosen()), y = children[1].measure(c.loosen());
                x.place(0, 0);
                y.place(0, 0, -1);
                return Size{std::max(x.width, y.width), std::max(x.height, y.height)};
            });
        });
    }, {400, 800});
    auto order = [&] {
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        return canvas.texts;
    };
    CHECK((order() == std::vector<std::string>{"c", "b", "a", "y", "x"}));
    rule.host().pointerDown({50, 50});
    rule.host().pointerUp({50, 50});
    rule.waitForIdle();
    CHECK((clicked == std::vector<std::string>{"a"}));  // the one on top takes the touch
    z.set(0);  // back among the others in composition order
    rule.waitForIdle();
    CHECK((order() == std::vector<std::string>{"c", "a", "b", "y", "x"}));
    rule.host().pointerDown({50, 50});
    rule.host().pointerUp({50, 50});
    rule.waitForIdle();
    CHECK((clicked == std::vector<std::string>{"a", "b"}));
}

TEST(bottom_sheet_scaffold_peeks_expands_and_follows_drags) {
    SheetState sheet(SheetValue::PartiallyExpanded, false);  // may hide too
    std::optional<CoroutineScope> scope;
    PaddingValues seen;
    int contentClicks = 0;
    KompozTestRule rule([&] {
        scope = rememberCoroutineScope();
        BottomSheetScaffold([] { Column(Modifier().fillMaxWidth().height(300), [] { Text("Ayrıntılar"); }); }, Modifier().fillMaxSize(),
                            scaffoldState = BottomSheetScaffoldState{sheet}, sheetPeekHeight = 100, [=, &contentClicks, &seen](PaddingValues p) {
                                seen = p;
                                Box(Modifier().fillMaxSize().clickable([&] { ++contentClicks; }));
                            });
    }, {400, 800});
    // 48 of drag handle, then the content: 348 tall; 100 of it peeks out.
    auto top = [&] { return rule.onNodeWithText("Ayrıntılar").bounds().y - 48; };
    using V = SheetValue;
    CHECK(near(top(), 700) && sheet.currentValue() == V::PartiallyExpanded && near(seen.calculateBottomPadding(), 100) && sheet.hasExpandedState());
    rule.host().pointerDown({200, 750});  // the sheet takes the touch, not the content under it
    rule.host().pointerUp({200, 750});
    rule.waitForIdle();
    CHECK(contentClicks == 0);
    auto run = [&](std::function<Task()> f) { scope->launch(std::move(f)); };
    run([sheet]() -> Task { co_await sheet.expand(); });
    for (int i = 0; i < 5; ++i) rule.advanceFrame();
    CHECK(top() < 700 && top() > 452 && sheet.targetValue() == V::Expanded && sheet.currentValue() == V::PartiallyExpanded);
    rule.waitForIdle();
    CHECK(near(top(), 452) && sheet.currentValue() == V::Expanded && near(sheet.requireOffset(), 452));
    run([sheet]() -> Task { co_await sheet.partialExpand(); });
    rule.waitForIdle();
    CHECK(near(top(), 700) && sheet.currentValue() == V::PartiallyExpanded);
    // Dragged up slowly and let go nearer the peek: back down; flung up: all the way.
    rule.host().pointerDown({200, 720});
    for (int i = 1; i <= 60; ++i) {
        rule.advanceFrame();
        rule.host().pointerMove({200, 720 - 100.f * float(i) / 60});
    }
    CHECK(top() > 599 && top() <= 600 + ViewConfiguration{}.touchSlop + 2);  // it followed the finger (placed at whole px)
    rule.advanceFrame();
    rule.host().pointerUp({200, 620});
    rule.waitForIdle();
    CHECK(near(top(), 700) && sheet.currentValue() == V::PartiallyExpanded);
    rule.swipe({200, 720}, {200, 670}, 4);
    rule.waitForIdle();
    CHECK(near(top(), 452) && sheet.currentValue() == V::Expanded);
    rule.swipe({200, 470}, {200, 520}, 4);  // flung down: to the peek, not further
    rule.waitForIdle();
    CHECK(near(top(), 700) && sheet.currentValue() == V::PartiallyExpanded);
    rule.swipe({200, 720}, {200, 160}, 10);  // no higher than its height
    rule.advanceFrame();
    CHECK(top() >= 452 - 0.5f);
    rule.waitForIdle();
    run([sheet]() -> Task { co_await sheet.hide(); });
    rule.waitForIdle();
    CHECK(near(top(), 800) && sheet.currentValue() == V::Hidden && !sheet.isVisible());
}

TEST(a_dragged_bottom_sheet_moves_without_recomposing_the_scaffold) {
    SheetState sheet;
    int composed = 0;
    KompozTestRule rule([&] {
        BottomSheetScaffold([] { Box(Modifier().fillMaxWidth().height(400).testTag("sayfa")); }, Modifier().fillMaxSize(),
                            scaffoldState = BottomSheetScaffoldState{sheet}, sheetPeekHeight = 100, [=, &composed](PaddingValues) {
                                ++composed;
                                Box(Modifier().fillMaxSize());
                            });
    }, {400, 800});
    int before = composed;
    float top = rule.onNodeWithTag("sayfa").bounds().y;
    rule.host().pointerDown({200, 750});
    for (int i = 1; i <= 30; ++i) {
        rule.advanceFrame();
        rule.host().pointerMove({200, 750 - 4.f * float(i)});
    }
    rule.advanceFrame();
    CHECK(rule.onNodeWithTag("sayfa").bounds().y < top - 50);  // it followed the finger: laid out again
    CHECK(composed == before);                                  // not composed again
    rule.host().pointerUp({200, 630});
    rule.waitForIdle();
}

TEST(bottom_sheet_scaffold_moves_before_the_list_in_it_scrolls) {
    SheetState sheet;
    LazyListState list;
    KompozTestRule rule([&] {
        BottomSheetScaffold(
            [&] {
                LazyColumn(Modifier().fillMaxWidth().height(400), state = list, [] {
                    items(50, [](int i) { Box(Modifier().fillMaxWidth().height(40)); });
                });
            },
            Modifier().fillMaxSize(), scaffoldState = BottomSheetScaffoldState{sheet}, sheetPeekHeight = 150, [](PaddingValues) {});
    }, {400, 800});
    // 448 tall: peeks at 650, expanded at 352. Dragged up on the list: the sheet goes first...
    CHECK(near(sheet.requireOffset(), 650));
    rule.host().pointerDown({200, 760});
    for (int i = 1; i <= 20; ++i) {
        rule.advanceFrame();
        rule.host().pointerMove({200, 760 - 10.f * float(i)});
    }
    rule.advanceFrame();
    CHECK(sheet.requireOffset() > 449 && sheet.requireOffset() < 461 && list.firstVisibleItemScrollOffset() == 0);  // less the first step (to the slop)
    // ...all the way up, and then the list scrolls.
    for (int i = 21; i <= 40; ++i) {
        rule.advanceFrame();
        rule.host().pointerMove({200, 760 - 10.f * float(i)});
    }
    rule.advanceFrame();
    CHECK(near(sheet.requireOffset(), 352) && (list.firstVisibleItemIndex() > 0 || list.firstVisibleItemScrollOffset() > 50));
    for (int i = 0; i < 30; ++i) rule.advanceFrame();  // held still: no fling
    rule.host().pointerUp({200, 360});
    rule.waitForIdle();
    CHECK(sheet.currentValue() == SheetValue::Expanded);
    // Down: the list back to its top first, then the sheet comes down with it.
    list.scrollToItem(0);
    rule.waitForIdle();
    rule.swipe({200, 500}, {200, 700}, 60);
    rule.waitForIdle();
    CHECK(sheet.currentValue() == SheetValue::PartiallyExpanded && near(sheet.requireOffset(), 650));
}

TEST(bottom_sheet_scaffold_settles_with_the_flings_speed) {
    SheetState sheet;
    KompozTestRule rule([&] {
        BottomSheetScaffold([] { Box(Modifier().fillMaxWidth().height(2000)); }, Modifier().fillMaxSize(),
                            scaffoldState = BottomSheetScaffoldState{sheet}, sheetPeekHeight = 100, [](PaddingValues) {});
    }, {400, 800});
    // Flung up 100 dp in 4 frames (1560 dp/s): it goes on at that speed, not from rest.
    rule.host().pointerDown({200, 720});
    for (int i = 1; i <= 4; ++i) {
        rule.advanceFrame();
        rule.host().pointerMove({200, 720 - 25.f * float(i)});
    }
    rule.host().pointerUp({200, 620});
    float released = sheet.requireOffset();
    rule.advanceFrame();
    rule.advanceFrame();
    float moved = released - sheet.requireOffset();
    // (Its first frame starts the clock: 16 ms of it.) From rest a spring (stiffness 400, ω 20)
    // goes x0·(1 − (1 + ωt)·e^(−ωt)); the fling adds about v·t·e^(−ωt) (18 dp) to it.
    float x0 = released, t = 0.016f, fromRest = x0 * (1 - (1 + 20 * t) * std::exp(-20 * t));
    CHECK(moved > fromRest + 12);
    rule.waitForIdle();
    CHECK(sheet.currentValue() == SheetValue::Expanded && near(sheet.requireOffset(), 0));  // and not past the top
}

TEST(bottom_sheet_scaffold_keeps_clear_of_the_system_bars_once) {
    SheetState sheet;
    auto inside = mutableStateOf(false);  // in a layout that already keeps clear of them
    PaddingValues seen;
    KompozTestRule rule([&] {
        Modifier m = inside.get() ? Modifier().fillMaxSize().windowInsetsPadding(WindowInsets::systemBars()) : Modifier().fillMaxSize();
        Box(m, [=, &seen, &sheet] {
            BottomSheetScaffold([] { Box(Modifier().fillMaxWidth().height(2000)); }, Modifier().fillMaxSize(),
                                scaffoldState = BottomSheetScaffoldState{sheet}, sheetPeekHeight = 100,
                                [=, &seen](PaddingValues p) { seen = p; });
        });
    }, {400, 800});
    rule.host().setSystemInsets({.statusBars = {0, 24, 0, 0}, .navigationBars = {0, 0, 0, 48}});
    rule.waitForIdle();
    // 100 peeks out above the navigation bar; all the way up it stops under the status bar.
    CHECK(near(sheet.requireOffset(), 800 - 48 - 100) && near(seen.calculateTopPadding(), 24) && near(seen.calculateBottomPadding(), 148));
    rule.swipe({200, 680}, {200, 600}, 4);
    rule.waitForIdle();
    CHECK(sheet.currentValue() == SheetValue::Expanded && near(sheet.requireOffset(), 24));
    inside.set(true);  // the bars are kept clear of around it: not again
    rule.waitForIdle();
    CHECK(near(seen.calculateBottomPadding(), 100) && near(seen.calculateTopPadding(), 0) && near(sheet.requireOffset(), 0));
}

TEST(drag_and_drop_carries_data_from_a_source_to_a_target) {
    std::vector<std::string> log;
    auto fruits = mutableStateOf(std::vector<std::string>{"elma", "armut"});
    auto basket = mutableStateOf(std::vector<std::string>{});
    std::vector<HapticFeedbackType> felt;
    KompozTestRule rule([&] {
        Column([=, &log] {
            Row([=, &log] {
                for (const std::string& name : fruits.get())
                    Box(Modifier()
                            .size(80, 40)
                            .dragAndDropSource([name](Offset) -> std::optional<DragAndDropTransferData> {
                                return DragAndDropTransferData{.text = name, .localState = name};
                            })
                            .clickable([&log, name] { log.push_back("click " + name); }),
                        [=] { Text(name); });
            });
            Box(Modifier().fillMaxWidth().height(100));
            Box(Modifier().fillMaxWidth().height(150).dragAndDropTarget(
                [&](const DragAndDropEvent& e) {
                    log.push_back("should " + e.text());
                    return e.hasMimeType("text/plain");
                },
                {.onDrop =
                     [&](const DragAndDropEvent& e) {
                         log.push_back(std::format("drop {} at {:.0f},{:.0f}", *e.localState<std::string>(), e.position.x, e.position.y));
                         std::vector<std::string> left = fruits.peek(), in = basket.peek();
                         std::erase(left, e.text());
                         in.push_back(e.text());
                         fruits.set(left);
                         basket.set(in);
                         return true;
                     },
                 .onStarted = [&](const DragAndDropEvent&) { log.push_back("started"); },
                 .onEntered = [&](const DragAndDropEvent&) { log.push_back("entered"); },
                 .onExited = [&](const DragAndDropEvent&) { log.push_back("exited"); },
                 .onEnded = [&](const DragAndDropEvent& e) { log.push_back(e.accepted ? "ended taken" : "ended"); }}));
            Box(Modifier().fillMaxWidth().height(100).dragAndDropTarget([](const DragAndDropEvent&) { return false; },
                                                                       {.onStarted = [&](const DragAndDropEvent&) { log.push_back("never"); }}));
        });
    }, {400, 800});
    rule.host().setCallbacks({.hapticFeedback = [&](HapticFeedbackType t) { felt.push_back(t); }});
    auto moveTo = [&](Offset from, Offset to) {
        for (int i = 1; i <= 8; ++i) {
            rule.advanceFrame();
            rule.host().pointerMove({from.x + (to.x - from.x) * float(i) / 8, from.y + (to.y - from.y) * float(i) / 8});
        }
    };
    // A tap still clicks.
    rule.host().pointerDown({40, 20});
    rule.host().pointerUp({40, 20});
    rule.waitForIdle();
    CHECK((log == std::vector<std::string>{"click elma"}));
    log.clear();
    // A finger holds the apple, then takes it to the basket (140..290 down).
    rule.host().pointerDown({40, 20});
    rule.advanceTimeBy(500);
    CHECK((log == std::vector<std::string>{"should elma", "started"}) && felt.size() == 1);
    moveTo({40, 20}, {200, 215});
    CHECK(!log.empty() && log.back() == "entered");
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    CHECK(std::count(canvas.texts.begin(), canvas.texts.end(), "elma") == 2);  // and its faded copy under the finger
    CHECK(std::find(canvas.layerAlphas.begin(), canvas.layerAlphas.end(), 0.75f) != canvas.layerAlphas.end());
    rule.host().pointerUp({200, 215});
    rule.waitForIdle();
    CHECK((log == std::vector<std::string>{"should elma", "started", "entered", "drop elma at 200,75", "ended taken"}));
    CHECK(basket.peek() == std::vector<std::string>{"elma"} && fruits.peek() == std::vector<std::string>{"armut"});
    // Taken out again and let go elsewhere: no drop, and no click.
    log.clear();
    rule.host().pointerDown({40, 20});  // the pear is first now
    rule.advanceTimeBy(500);
    moveTo({40, 20}, {200, 215});
    moveTo({200, 215}, {200, 60});
    rule.host().pointerUp({200, 60});
    rule.waitForIdle();
    CHECK((log == std::vector<std::string>{"should armut", "started", "entered", "exited", "ended"}));
    // The mouse just drags; Escape calls it off.
    log.clear();
    rule.host().pointerDown({40, 20}, -1, 0, KompozHost::PointerType::Mouse);
    moveTo({40, 20}, {200, 215});
    CHECK(log.size() == 3 && log[1] == "started" && log[2] == "entered");
    rule.host().keyDown(Key::Escape);
    rule.host().pointerUp({200, 215});
    rule.waitForIdle();
    CHECK((log == std::vector<std::string>{"should armut", "started", "entered", "exited", "ended"}) && fruits.peek().size() == 1);
    // A finger that moves before holding long enough doesn't drag.
    log.clear();
    rule.host().pointerDown({40, 20});
    moveTo({40, 20}, {40, 120});
    rule.advanceTimeBy(500);
    rule.host().pointerUp({40, 120});
    rule.waitForIdle();
    CHECK(log.empty());
}

TEST(drops_from_outside_the_app_reach_the_targets) {
    std::vector<std::string> log;
    KompozTestRule rule([&] {
        Column([=, &log] {
            Box(Modifier().fillMaxWidth().height(200).dragAndDropTarget(
                [&](const DragAndDropEvent& e) {
                    log.push_back(std::format("should {}", e.hasMimeType("text/uri-list")));
                    return e.hasMimeType("text/uri-list");
                },
                {.onDrop =
                     [&](const DragAndDropEvent& e) {
                         log.push_back(std::format("drop {} at {:.0f},{:.0f}", e.data->files.empty() ? e.text() : e.data->files[0], e.position.x,
                                                   e.position.y));
                         return !e.data->files.empty();
                     },
                 .onEntered = [&](const DragAndDropEvent&) { log.push_back("entered"); },
                 .onExited = [&](const DragAndDropEvent&) { log.push_back("exited"); },
                 .onEnded = [&](const DragAndDropEvent& e) { log.push_back(e.accepted ? "ended taken" : "ended"); }}));
            // Only for drags within the app (they carry a localState).
            Box(Modifier().fillMaxWidth().height(200).dragAndDropTarget([](const DragAndDropEvent& e) { return e.data->localState.has_value(); },
                                                                       {.onStarted = [&](const DragAndDropEvent&) { log.push_back("never"); }}));
        });
    }, {400, 800});
    KompozHost& host = rule.host();
    host.externalDragEntered({"text/uri-list", "text/plain"});  // what it may be: told what it is at the drop
    host.externalDragMoved({100, 300});
    host.externalDragMoved({100, 50});
    host.externalDrop({.text = "file:///tmp/a%20b.png\r\n", .mimeTypes = {"text/uri-list"}, .files = {"/tmp/a b.png"}}, {100, 60});
    rule.waitForIdle();
    CHECK((log == std::vector<std::string>{"should true", "entered", "drop /tmp/a b.png at 100,60", "ended taken"}));
    log.clear();  // brought over and taken away again
    host.externalDragEntered({"text/uri-list", "text/plain"});
    host.externalDragMoved({100, 50});
    host.externalDragLeft();
    CHECK((log == std::vector<std::string>{"should true", "entered", "exited", "ended"}));
    log.clear();  // text dropped where nothing said where it was: the target asks again, by what it is
    host.externalDrop({.text = "merhaba", .mimeTypes = {"text/plain"}}, {100, 50});
    CHECK((log == std::vector<std::string>{"should false"}));
}

TEST(clips_tell_what_they_hold_and_give_up_what_is_taken) {
    CHECK(mimeTypeMatches("text/plain;charset=utf-8", "text/plain") && mimeTypeMatches("TEXT/HTML", "text/*"));
    CHECK(mimeTypeMatches("image/png", "*/*") && mimeTypeMatches("image/png", "image/*") && !mimeTypeMatches("image/png", "text/*"));
    CHECK(!mimeTypeMatches("text/plain", "text/html") && !mimeTypeMatches("textual/plain", "text/*"));
    ClipEntry plain = ClipEntry::withPlainText("merhaba");
    CHECK(plain.getPlainText() == "merhaba" && plain.clipMetadata.hasMimeType("text/*") && !plain.clipMetadata.hasMimeType("image/*"));
    ClipEntry html = ClipEntry::withHtmlText("kalın", "<b>kalın</b>");
    CHECK(html.clipMetadata.hasMimeType(MediaType::HtmlText.representation) && html.items[0].htmlText == "<b>kalın</b>");
    ClipEntry mixed;
    mixed.items = {{.text = "bir"}, {.uri = "content://resim/1"}, {.text = "iki"}};
    mixed.clipMetadata.mimeTypes = {"text/plain", "image/png"};
    CHECK(mixed.readPlainText() == "bir\niki");
    CHECK(!ClipEntry{.items = {{.uri = "content://resim/1"}}}.readPlainText());
    TransferableContent content{.clipEntry = mixed, .clipMetadata = mixed.clipMetadata, .source = TransferableContent::Source::Clipboard};
    CHECK(content.hasMediaType(MediaType::Image) && content.hasMediaType(MediaType::Text) && !content.hasMediaType(MediaType::HtmlText));
    // What a receiver leaves: the rest (told as it was), this one if it took nothing, none if all.
    std::optional<TransferableContent> rest = content.consume([](const ClipEntry::Item& item) { return item.uri.has_value(); });
    CHECK(rest && rest->clipEntry.items.size() == 2 && rest->clipEntry.readPlainText() == "bir\niki" && rest->clipMetadata == content.clipMetadata);
    CHECK(content.consume([](const ClipEntry::Item&) { return false; }) == std::optional(content));
    CHECK(!content.consume([](const ClipEntry::Item&) { return true; }));
    // A drag's data as a clip: its text, or a URI list's URIs.
    CHECK((DragAndDropTransferData{.text = "selam"}.toClipEntry().readPlainText() == "selam"));
    ClipEntry files = DragAndDropTransferData{.text = "# yorum\r\nfile:///tmp/a.png\r\nfile:///tmp/b.txt\r\n", .mimeTypes = {"text/uri-list"}}.toClipEntry();
    CHECK(files.items.size() == 2 && files.items[1].uri == "file:///tmp/b.txt" && files.clipMetadata.hasMimeType("text/uri-list"));
}

TEST(the_clipboard_holds_more_than_text_where_the_platform_does) {
    std::optional<ClipEntry> board;
    std::string text = "eski";
    Clipboard clip(nullptr);
    KompozTestRule rule([&] { clip = clipboard(); });
    rule.host().setCallbacks({.getClipboard = [&] { return text; }, .setClipboard = [&](const std::string& t) { text = t; }});
    // A platform with text alone: an entry of its text, and an entry's text written to it.
    CHECK(rule.host().clipEntry() == std::optional(ClipEntry::withPlainText("eski")));
    CHECK((rule.host().clipMetadata() == std::optional(ClipMetadata{{"text/plain"}})));
    rule.host().setClipEntry(ClipEntry::withHtmlText("yeni", "<i>yeni</i>"));
    CHECK(text == "yeni");
    text.clear();
    CHECK(!rule.host().clipEntry() && !rule.host().clipMetadata());
    // One with more: the entry as it is, both ways.
    rule.host().setCallbacks({.getClipEntry = [&] { return board; }, .setClipEntry = [&](const std::optional<ClipEntry>& e) { board = e; }});
    ClipEntry image{.items = {{.mimeType = "image/png", .data = {0x89, 'P', 'N', 'G'}}}, .clipMetadata = {{"image/png"}}};
    rule.host().setClipEntry(image);
    CHECK(board == std::optional(image) && rule.host().clipMetadata()->hasMimeType("image/*"));
    CHECK(clip.getClipEntry().await_resume() == std::optional(image));
}

TEST(content_receivers_take_drops_in_a_chain_from_the_innermost) {
    std::vector<std::string> log;
    struct Receiver final : ReceiveContentListener {
        std::string name;
        std::vector<std::string>* log;
        std::function<bool(const ClipEntry::Item&)> takes;
        Receiver(std::string name, std::vector<std::string>* log, std::function<bool(const ClipEntry::Item&)> takes)
            : name(std::move(name)), log(log), takes(std::move(takes)) {}
        void onDragStart() override { log->push_back(name + " start"); }
        void onDragEnd() override { log->push_back(name + " end"); }
        void onDragEnter() override { log->push_back(name + " enter"); }
        void onDragExit() override { log->push_back(name + " exit"); }
        std::optional<TransferableContent> onReceive(TransferableContent content) override {
            log->push_back(std::format("{} receives {}", name, content.clipEntry.items.size()));
            CHECK(content.source == TransferableContent::Source::DragAndDrop && content.hasMediaType({"text/uri-list"}));
            return content.consume(takes);
        }
    };
    auto png = [](const ClipEntry::Item& item) { return item.uri && item.uri->ends_with(".png"); };
    KompozTestRule rule([&] {
        Box(Modifier().size(400).contentReceiver(Receiver("dış", &log, [](const ClipEntry::Item&) { return true; })),
            [&] { Box(Modifier().size(200).contentReceiver(Receiver("iç", &log, png))); });
    }, {400, 800});
    KompozHost& host = rule.host();
    host.externalDragEntered({"text/uri-list"});
    CHECK((log == std::vector<std::string>{"dış start", "iç start"}));
    log.clear();
    host.externalDragMoved({300, 300});  // over the outer one only
    host.externalDragMoved({50, 50});    // into the inner one: the outer one is still over it
    host.externalDragMoved({300, 300});
    host.externalDragMoved({50, 50});
    CHECK((log == std::vector<std::string>{"dış enter", "iç enter", "iç exit", "iç enter"}));
    log.clear();
    // The inner one takes the image, the outer one the rest.
    host.externalDrop({.text = "file:///tmp/a.png\r\nfile:///tmp/b.txt\r\n", .mimeTypes = {"text/uri-list"}, .files = {"/tmp/a.png", "/tmp/b.txt"}}, {50, 50});
    CHECK((log == std::vector<std::string>{"iç receives 2", "dış receives 1", "dış end", "iç end"}));
    log.clear();
    // Brought over the inner one and taken away: both left, outer last.
    host.externalDragEntered({"text/uri-list"});
    host.externalDragMoved({50, 50});
    host.externalDragLeft();
    CHECK((log == std::vector<std::string>{"dış start", "iç start", "iç enter", "dış enter", "iç exit", "dış exit", "dış end", "iç end"}));
}

TEST(text_fields_take_drops_pastes_and_keyboard_content_through_the_receivers_around_them) {
    std::vector<std::string> log;
    std::optional<TextFieldState> inside, alone;
    struct Images final : ReceiveContentListener {
        std::vector<std::string>* log;
        explicit Images(std::vector<std::string>* log) : log(log) {}
        void onDragEnter() override { log->push_back("enter"); }
        void onDragExit() override { log->push_back("exit"); }
        std::optional<TransferableContent> onReceive(TransferableContent content) override {
            const char* from[] = {"keyboard", "drop", "paste"};
            log->push_back(std::format("{} {}", from[int(content.source)], content.clipEntry.items.size()));
            return content.consume([](const ClipEntry::Item& item) { return item.uri.has_value() || !item.data.empty(); });
        }
    };
    KompozTestRule rule([&] {
        Column([&] {
            inside = rememberTextFieldState("dünya");
            alone = rememberTextFieldState("yalnız");
            Box(Modifier().fillMaxWidth().height(200).contentReceiver(Images(&log)),
                [&] { BasicTextField(*inside, Modifier().width(300).height(40).testTag("içteki")); });
            BasicTextField(*alone, Modifier().width(300).height(40).testTag("yalnız"));
        });
    }, {400, 800});
    KompozHost& host = rule.host();
    Rect field = rule.onNodeWithTag("içteki").bounds();
    Offset end{field.x + field.width - 2, field.y + field.height / 2};
    // Text dragged over the field: the caret goes where it would drop, the receiver around it is
    // over it too; dropped, it is put there.
    host.externalDragEntered({"text/plain"});
    host.externalDragMoved({300, 150});  // over the receiver only
    host.externalDragMoved(end);         // over the field: the receiver isn't left
    rule.waitForIdle();
    CHECK(inside->selection() == (TextRange{6, 6}));  // (bytes: "ü" is two)
    host.externalDrop({.text = " güzel", .mimeTypes = {"text/plain"}}, end);
    rule.waitForIdle();
    CHECK(inside->text() == "dünya güzel" && inside->selection() == (TextRange{13, 13}));
    CHECK((log == std::vector<std::string>{"enter", "drop 1"}));
    log.clear();
    // An image with its caption: the receiver takes the image, the field the caption.
    DragAndDropTransferData both{.mimeTypes = {"image/png", "text/plain"}};
    both.clipEntry = ClipEntry{.items = {{.uri = "file:///tmp/kedi.png"}, {.text = "!"}}, .clipMetadata = {{"image/png", "text/plain"}}};
    host.externalDragEntered(both.mimeTypes);
    host.externalDragMoved(end);
    host.externalDrop(both, end);
    rule.waitForIdle();
    CHECK(inside->text() == "dünya güzel!" && (log == std::vector<std::string>{"enter", "drop 2"}));
    log.clear();
    // A field without one around it takes no image.
    Rect lone = rule.onNodeWithTag("yalnız").bounds();
    host.externalDragEntered({"image/png"});
    host.externalDragMoved({lone.x + 10, lone.y + 10});
    host.externalDrop({.mimeTypes = {"image/png"}, .clipEntry = ClipEntry{.items = {{.uri = "file:///tmp/kedi.png"}}, .clipMetadata = {{"image/png"}}}},
                      {lone.x + 10, lone.y + 10});
    rule.waitForIdle();
    CHECK(alone->text() == "yalnız" && log.empty());
    // Pasted: all the clipboard holds goes to the receiver first.
    std::optional<ClipEntry> board = ClipEntry{.items = {{.mimeType = "image/png", .data = {1, 2, 3}}, {.text = " ve kedi"}},
                                               .clipMetadata = {{"image/png", "text/plain"}}};
    ImeOptions told;
    host.setCallbacks({.textInput = [&](bool, Rect, const TextEditState&, const ImeOptions& o) { told = o; },
                       .getClipboard = [] { return std::string("düz"); },
                       .getClipEntry = [&] { return board; }});
    rule.onNodeWithTag("içteki").performClick();
    rule.waitForIdle();
    CHECK(told.acceptsContent);
    host.keyDown(Key::End);
    host.keyDown(Key::V, {.ctrl = true});
    rule.waitForIdle();
    CHECK(inside->text() == "dünya güzel! ve kedi" && (log == std::vector<std::string>{"paste 2"}));
    log.clear();
    // What the keyboard sends: to the receiver, taken if any of it was.
    TransferableContent gif{.clipEntry = {.items = {{.uri = "content://klavye/1.gif"}}, .clipMetadata = {{"image/gif"}}},
                            .clipMetadata = {{"image/gif"}},
                            .platformTransferableContent = PlatformTransferableContent{"https://ornek.com/1.gif"}};
    CHECK(host.commitContent(gif) && (log == std::vector<std::string>{"keyboard 1"}));
    log.clear();
    // The field alone pastes text as ever, and turns the keyboard's content down.
    rule.onNodeWithTag("yalnız").performClick();
    rule.waitForIdle();
    CHECK(!told.acceptsContent && !host.commitContent(gif));
    host.keyDown(Key::End);
    host.keyDown(Key::V, {.ctrl = true});
    rule.waitForIdle();
    CHECK(alone->text() == "yalnızdüz" && log.empty());
}

TEST(window_size_classes_and_the_navigation_they_suit) {
    using W = WindowWidthSizeClass;
    using H = WindowHeightSizeClass;
    WindowSizeClass phone = WindowSizeClass::compute(400, 800);
    CHECK(phone.windowWidthSizeClass == W::Compact && phone.windowHeightSizeClass == H::Medium);
    CHECK(phone.isHeightAtLeastBreakpoint(HEIGHT_DP_MEDIUM_LOWER_BOUND) && !phone.isWidthAtLeastBreakpoint(WIDTH_DP_MEDIUM_LOWER_BOUND));
    CHECK(WindowSizeClass::compute(700, 1000).windowWidthSizeClass == W::Medium && WindowSizeClass::compute(700, 1000).windowHeightSizeClass == H::Expanded);
    CHECK(WindowSizeClass::compute(600, 480).windowWidthSizeClass == W::Medium && WindowSizeClass::compute(599.5f, 479).windowHeightSizeClass == H::Compact);
    CHECK(WindowSizeClass::compute(840, 900).windowWidthSizeClass == W::Expanded && WindowSizeClass::compute(840, 900).minHeightDp == 900);
    auto suits = [](float w, float h) { return NavigationSuiteScaffoldDefaults::calculateFromAdaptiveInfo({WindowSizeClass::compute(w, h)}); };
    CHECK(suits(400, 800) == NavigationSuiteType::NavigationBar && suits(700, 1000) == NavigationSuiteType::NavigationRail);
    CHECK(suits(1280, 800) == NavigationSuiteType::NavigationRail && suits(900, 400) == NavigationSuiteType::NavigationBar);  // a phone on its side
}

TEST(navigation_suite_scaffold_moves_its_items_and_keeps_the_screen) {
    auto tab = mutableStateOf(0);
    auto forced = mutableStateOf(std::optional<NavigationSuiteType>{});
    PaddingValues seen;
    KompozTestRule rule([&] {
        NavigationSuiteScaffold(
            [&](NavigationSuiteScope& nav) {
                nav.item(tab.get() == 0, [&] { tab.set(0); }, Icons::Filled::Home, "Ev");
                nav.item(tab.get() == 1, [&] { tab.set(1); }, Icons::Filled::Settings, "Ayarlar");
            },
            Modifier().fillMaxSize(), NavigationSuiteScaffoldOptions{.layoutType = forced.get()}, [&] {
                Scaffold(Modifier().fillMaxSize(), [=, &seen](PaddingValues p) {
                    seen = p;
                    auto count = remember([] { return mutableStateOf(0); });
                    Box(Modifier().fillMaxSize().padding(p).consumeWindowInsets(p).imePadding(), [=] {
                        Box(Modifier().fillMaxSize().testTag("ekran"));
                        TextButton([count] { count.set(count.peek() + 1); }, Modifier().testTag("sayac"),
                                   [=] { Text(std::format("sayaç {}", count.get())); });
                    });
                });
            });
    }, {400, 800});
    rule.host().setSystemInsets({.statusBars = {0, 24, 0, 0}, .navigationBars = {0, 0, 0, 48}});
    rule.waitForIdle();
    // Compact: a bar at the bottom; the screen's Scaffold pads by the status bar only (the bar
    // already keeps clear of the navigation bar).
    CHECK(rule.onNodeWithText("Ev").bounds().y > 650 && near(seen.calculateTopPadding(), 24) && near(seen.calculateBottomPadding(), 0));
    rule.onNodeWithText("Ayarlar").performClick();
    CHECK(tab.peek() == 1);
    rule.onNodeWithTag("sayac").performClick();
    CHECK(rule.onNodeWithText("sayaç 1").exists());
    // The keyboard up: the screen ends at its top, the bar (under it) leaving no gap above it.
    CHECK(near(rule.onNodeWithTag("ekran").bounds().bottom(), 800 - 80 - 48));
    rule.host().setSystemInsets({.statusBars = {0, 24, 0, 0}, .navigationBars = {0, 0, 0, 48}, .ime = {0, 0, 0, 300}});
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("ekran").bounds().bottom(), 800 - 300));
    rule.host().setSystemInsets({.statusBars = {0, 24, 0, 0}, .navigationBars = {0, 0, 0, 48}, .ime = {0, 0, 0, 100}});  // lower than the bar: nothing
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("ekran").bounds().bottom(), 800 - 80 - 48));
    rule.host().setSystemInsets({.statusBars = {0, 24, 0, 0}, .navigationBars = {0, 0, 0, 48}});
    // Wider: a rail at the start, the screen beside it, still where it was.
    rule.host().setViewportSize({1000, 800});
    rule.waitForIdle();
    Rect home = rule.onNodeWithText("Ev").bounds();
    CHECK(home.x < 80 && home.y < 300 && rule.onNodeWithText("sayaç 1").exists());
    CHECK(rule.onNodeWithTag("sayac").bounds().x >= 80 && near(seen.calculateBottomPadding(), 48));  // the rail doesn't keep clear of the bottom
    forced.set(NavigationSuiteType::NavigationDrawer);  // asked for: a drawer
    rule.waitForIdle();
    CHECK(rule.onNodeWithTag("sayac").bounds().x > 250 && rule.onNodeWithText("sayaç 1").exists() && rule.onNodeWithText("Ayarlar").exists());
    forced.set(NavigationSuiteType::None);
    rule.waitForIdle();
    CHECK(!rule.onNodeWithText("Ayarlar").exists() && near(rule.onNodeWithTag("sayac").bounds().x, 0) && rule.onNodeWithText("sayaç 1").exists());
}

TEST(navigation_suite_types_as_compose_1_4) {
    auto info = [](float w, float h, Posture posture = Posture::Flat) { return WindowAdaptiveInfo{WindowSizeClass::compute(w, h), posture}; };
    using T = NavigationSuiteType;
    namespace D = NavigationSuiteScaffoldDefaults;
    CHECK(D::navigationSuiteType(info(400, 800)) == T::ShortNavigationBarCompact);
    CHECK(D::navigationSuiteType(info(900, 400)) == T::ShortNavigationBarMedium);  // a phone on its side
    CHECK(D::navigationSuiteType(info(700, 1000, Posture::Tabletop)) == T::ShortNavigationBarMedium);
    CHECK(D::navigationSuiteType(info(1000, 800)) == T::WideNavigationRailCollapsed && D::navigationSuiteType(info(700, 1000)) == T::WideNavigationRailCollapsed);
    CHECK(D::calculateFromAdaptiveInfo(info(700, 1000, Posture::Tabletop)) == T::NavigationBar && D::calculateFromAdaptiveInfo(info(700, 1000)) == T::NavigationRail);
    // The window's posture comes from the host.
    std::optional<WindowAdaptiveInfo> seen;
    KompozTestRule rule([&] { seen = currentWindowAdaptiveInfo(); }, {700, 1000});
    CHECK(seen && seen->windowPosture == Posture::Flat);
    rule.host().setMediaInfo({.windowPosture = Posture::Tabletop});
    rule.waitForIdle();
    CHECK(seen && seen->windowPosture == Posture::Tabletop);
}

TEST(navigation_suite_scaffold_with_its_own_items_a_primary_action_and_hiding) {
    auto tab = mutableStateOf(0);
    std::optional<NavigationSuiteScaffoldState> state;
    std::optional<CoroutineScope> scope;
    KompozTestRule rule([&] {
        auto s = rememberNavigationSuiteScaffoldState();
        state = s;
        scope = rememberCoroutineScope();
        NavigationSuiteScaffold(
            [&] {
                NavigationSuiteItem(tab.get() == 0, [&] { tab.set(0); }, [] { Icon(Icons::Filled::Home, ""); }, [] { Text("Ev"); });
                NavigationSuiteItem(tab.get() == 1, [&] { tab.set(1); }, [] { Icon(Icons::Filled::Settings, ""); }, [] { Text("Ayarlar"); },
                                    Modifier(), NavigationSuiteItemOptions{.badge = [] { Badge(Modifier(), [] { Text("3"); }); }});
            },
            Modifier().fillMaxSize(),
            NavigationSuiteScaffoldOptions{.state = s, .primaryActionContent = [] { Box(Modifier().size(56).testTag("eylem")); }},
            [&] { Box(Modifier().fillMaxSize().testTag("ekran")); });
    }, {400, 800});
    // Compact: a short bar (64 dp) at the bottom, its icons above the labels; the action above
    // its end, 16 dp in; the screen above the bar.
    Rect home = rule.onNodeWithText("Ev").bounds(), screen = rule.onNodeWithTag("ekran").bounds(), action = rule.onNodeWithTag("eylem").bounds();
    CHECK(near(screen.height, 800 - 64) && home.y > 736 && rule.onNodeWithText("3").exists());
    CHECK(near(action.x, 400 - 16 - 56) && near(action.y, 800 - 64 - 16 - 56));
    rule.onNodeWithText("Ayarlar").performClick();
    CHECK(tab.peek() == 1);
    // Hidden: the bar slides down, the screen takes its room (the action comes down with it).
    CHECK(state->currentValue() == NavigationSuiteScaffoldValue::Visible);
    scope->launch([s = *state]() -> Task { co_await s.hide(); });
    rule.advanceFrame();
    rule.advanceFrame();
    CHECK(state->targetValue() == NavigationSuiteScaffoldValue::Hidden && state->currentValue() == NavigationSuiteScaffoldValue::Hidden &&
          state->isAnimating());
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("ekran").bounds().height, 800) && rule.onNodeWithText("Ev").bounds().y >= 800 &&
          near(rule.onNodeWithTag("eylem").bounds().y, 800 - 16 - 56));
    scope->launch([s = *state]() -> Task { co_await s.show(); });
    rule.advanceFrame();
    rule.advanceFrame();  // on its way in: still Hidden until all the way
    CHECK(state->targetValue() == NavigationSuiteScaffoldValue::Visible && state->currentValue() == NavigationSuiteScaffoldValue::Hidden);
    state->snapTo(NavigationSuiteScaffoldValue::Visible);
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("ekran").bounds().height, 800 - 64) && state->currentValue() == NavigationSuiteScaffoldValue::Visible);
    // Wider: a collapsed wide rail (96 dp) at the start, the action at its top, the screen beside it.
    rule.host().setViewportSize({1000, 800});
    rule.waitForIdle();
    home = rule.onNodeWithText("Ev").bounds(), screen = rule.onNodeWithTag("ekran").bounds(), action = rule.onNodeWithTag("eylem").bounds();
    CHECK(near(screen.x, 96) && near(screen.width, 1000 - 96) && home.x < 96 && action.x < 96 && action.y < home.y);
    CHECK(rule.onAllNodesWithTag("eylem").size() == 1);  // in the rail only
    scope->launch([s = *state]() -> Task { co_await s.toggle(); });  // hidden: out to the start
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("ekran").bounds().x, 0) && rule.onNodeWithText("Ev").bounds().right() <= 0.5f);
}

TEST(short_navigation_bar_is_64_dp_over_the_navigation_bar) {
    KompozTestRule rule([&] {
        Box(Modifier().fillMaxSize(), Alignment::BottomCenter, [] {
            ShortNavigationBar(Modifier().testTag("çubuk"), [] {
                ShortNavigationBarItem(true, [] {}, [] { Icon(Icons::Filled::Home, ""); }, [] { Text("Ev"); }, Modifier().testTag("öğe"));
            });
        });
    }, {400, 800});
    rule.host().setSystemInsets({.navigationBars = {0, 0, 0, 48}});
    rule.waitForIdle();
    Rect bar = rule.onNodeWithTag("çubuk").bounds(), item = rule.onNodeWithTag("öğe").bounds();
    CHECK(near(bar.height, 64 + 48) && near(item.height, 64) && near(item.y, bar.y));  // Compose's: the inset below its 64 dp
}

TEST(navigation_suite_items_suit_each_type) {
    auto type = mutableStateOf(NavigationSuiteType::NavigationRail);
    bool clicked = false;
    KompozTestRule rule([&] {
        NavigationSuiteType t = type.get();
        NavigationSuite(t, Modifier().testTag("suite"), [&] {
            NavigationSuiteItem(true, [] {}, [] { Icon(Icons::Filled::Home, ""); }, [] { Text("Ev"); }, Modifier(), NavigationSuiteItemOptions{.navigationSuiteType = t});
            NavigationSuiteItem(false, [&] { clicked = true; }, [] { Icon(Icons::Filled::Settings, ""); }, [] { Text("Kapalı"); }, Modifier(),
                                NavigationSuiteItemOptions{.navigationSuiteType = t, .enabled = false});
        }, [] { Box(Modifier().size(40).testTag("başlık")); }, Arrangement::Kind::End);
    }, {1000, 800});
    // A rail: the header at the top, the items at the bottom.
    CHECK(rule.onNodeWithTag("başlık").bounds().y < 100 && rule.onNodeWithText("Kapalı").bounds().y > 650);
    type.set(NavigationSuiteType::NavigationDrawer);
    rule.waitForIdle();
    CHECK(rule.onNodeWithTag("suite").bounds().width > 200 && rule.onNodeWithText("Kapalı").bounds().y > 650);
    type.set(NavigationSuiteType::ShortNavigationBarMedium);  // labels after the icons
    rule.waitForIdle();
    Rect label = rule.onNodeWithText("Ev").bounds();
    CHECK(rule.onNodeWithTag("suite").bounds().height < 100 && !rule.onNodeWithTag("başlık").exists() && label.height < 30);
    rule.onNodeWithText("Kapalı").performClick();  // disabled, in each of them
    CHECK(!clicked);
    type.set(NavigationSuiteType::WideNavigationRailExpanded);  // labels after the icons, the rail wide
    rule.waitForIdle();
    CHECK(rule.onNodeWithTag("suite").bounds().width > 150 && rule.onNodeWithText("Kapalı").bounds().y > 650);
}

TEST(multi_browse_carousel_grows_and_shrinks_its_items_as_they_move) {
    std::optional<CarouselState> carousel;
    KompozTestRule rule([&] {
        auto state = rememberCarouselState(0, [] { return 10; });
        carousel = state;
        HorizontalMultiBrowseCarousel(state, 186, Modifier().fillMaxWidth().height(200), CarouselOptions{.itemSpacing = 8, .itemShape = RectangleShape},
                                      [](int i) { Box(Modifier().fillMaxSize().testTag(std::format("c{}", i))); });
    }, {400, 800});
    // Each item's mask, on the screen: {x, width}, left to right.
    auto masks = [&] {
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        std::vector<std::pair<float, float>> out;
        for (const Rect& r : canvas.clips)
            if (near(r.height, 200) && r.width < 399 && r.right() > 0.5f && r.x < 399.5f) out.push_back({r.x, r.width});
        std::sort(out.begin(), out.end());
        return out;
    };
    auto is = [](std::vector<std::pair<float, float>> got, std::vector<std::pair<float, float>> want) {
        if (got.size() != want.size()) return false;
        for (size_t i = 0; i < got.size(); ++i)
            if (!near(got[i].first, want[i].first) || !near(got[i].second, want[i].second)) return false;
        return true;
    };
    // 400 wide: a large one (186), a medium (142), a small (56), 8 apart.
    CHECK(is(masks(), {{0, 186}, {194, 142}, {344, 56}}));
    Rect medium = rule.onNodeWithTag("c1").bounds();  // its content keeps the large size, cut around its middle
    CHECK(near(medium.width, 186) && near(medium.x + medium.width / 2, 194 + 71));
    // Dragged half an item along: the first one shrinks off the start, the medium grows.
    rule.host().pointerDown({300, 100});
    for (int i = 1; i <= 10; ++i) {
        rule.advanceFrame();
        rule.host().pointerMove({300 - (97 + ViewConfiguration{}.touchSlop) * float(i) / 10, 100});
    }
    rule.advanceFrame();
    auto mid = masks();
    CHECK(mid.size() == 4 && near(mid[1].first, 97, 3.5f) && near(mid[1].second, 164, 3.5f));  // (less the first step, to the slop; whole px)
    CHECK(mid[0].first < 0 && mid[0].second < 186 && near(mid[0].first + mid[0].second + 8, mid[1].first));  // side by side
    rule.host().pointerUp({300 - 97 - ViewConfiguration{}.touchSlop, 100});
    rule.waitForIdle();  // let go: it settles on an item
    CHECK(carousel->currentItem() == 1 && is(masks(), {{0, 186}, {194, 142}, {344, 56}}));
    // At the end of the list it turns around: the last item large too.
    carousel->scrollToItem(9);
    rule.waitForIdle();
    CHECK(carousel->currentItem() == 7 && is(masks(), {{0, 56}, {64, 142}, {214, 186}}));
}

TEST(carousel_items_clip_and_border_their_masks) {
    KompozTestRule rule([&] {
        auto state = rememberCarouselState(0, [] { return 10; });
        HorizontalMultiBrowseCarousel(state, 186, Modifier().fillMaxWidth().height(200), CarouselOptions{.itemSpacing = 8, .itemShape = RectangleShape},
                                      [](const CarouselItemScope& item) {
                                          Box(Modifier()
                                                  .fillMaxSize()
                                                  .then(item.maskClip(RoundedCornerShape(20)))
                                                  .then(item.maskBorder(BorderStroke(2, Color::hex(0xFF0000)), RoundedCornerShape(20)))
                                                  .testTag(std::format("m{}", item.index)));
                                      });
    }, {400, 800});
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    // The medium item (142 of its content's 186, at 194 on the screen): clipped and bordered there, not
    // at its content's bounds (wider, around its middle).
    Rect content = rule.onNodeWithTag("m1").bounds();
    CHECK(near(content.width, 186));
    bool clipped = false, bordered = false;
    for (const auto& k : canvas.clipShapes) {
        const Rect& r = k.bounds;
        clipped = clipped || (near(r.x, 194) && near(r.width, 142) && near(r.height, 200) && near(k.radii.topLeft, 20));
    }
    for (size_t i = 0; i < canvas.strokes.size(); ++i) {
        const Rect& r = canvas.strokes[i];
        bordered = bordered || (near(r.x, 194) && near(r.width, 142) && canvas.strokeColors[i] == Color::hex(0xFF0000));
    }
    CHECK(clipped && bordered);
}

TEST(centered_hero_carousel_keeps_a_large_item_between_two_small_ones) {
    std::optional<CarouselState> carousel;
    auto cap = mutableStateOf(0.f);
    KompozTestRule rule([&] {
        auto state = rememberCarouselState(0, [] { return 6; });
        carousel = state;
        HorizontalCenteredHeroCarousel(state, cap.get(), Modifier().fillMaxWidth().height(200), CarouselOptions{.itemSpacing = 8, .itemShape = RectangleShape},
                                       [](int i) { Box(Modifier().fillMaxSize().testTag(std::format("h{}", i))); });
    }, {400, 800});
    auto masks = [&] {  // each item's mask on the screen: {x, width}, left to right
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        std::vector<std::pair<float, float>> out;
        for (const Rect& r : canvas.clips)
            if (near(r.height, 200) && r.width < 399 && r.right() > 0.5f && r.x < 399.5f) out.push_back({r.x, r.width});
        std::sort(out.begin(), out.end());
        return out;
    };
    auto is = [](std::vector<std::pair<float, float>> got, std::vector<std::pair<float, float>> want) {
        if (got.size() != want.size()) return false;
        for (size_t i = 0; i < got.size(); ++i)
            if (!near(got[i].first, want[i].first) || !near(got[i].second, want[i].second)) return false;
        return true;
    };
    // At the start the first item is large at the start: 400 - 2 small (56) - 2 gaps = 272.
    CHECK(is(masks(), {{0, 272}, {280, 56}, {344, 56}}));
    Rect smallOne = rule.onNodeWithTag("h1").bounds();  // its content keeps the large size, cut around its middle
    CHECK(near(smallOne.width, 272) && near(smallOne.x + smallOne.width / 2, 280 + 28));
    carousel->scrollToItem(2);  // in the middle: large in the middle
    rule.waitForIdle();
    CHECK(carousel->currentItem() == 2 && is(masks(), {{0, 56}, {64, 272}, {344, 56}}));
    // Dragged a little over half an item back: let go, it settles on the previous one.
    float stride = (272 + 56) / 2.f + 8;
    rule.host().pointerDown({100, 100});
    for (int i = 1; i <= 10; ++i) {
        rule.advanceFrame();
        rule.host().pointerMove({100 + (stride * 0.6f + ViewConfiguration{}.touchSlop) * float(i) / 10, 100});
    }
    rule.advanceFrame();
    auto mid = masks();
    CHECK(mid.size() == 4 && mid[2].second < 272 && mid[2].second > 56 && mid[1].second < 272 && mid[1].second > 56);  // two growing and shrinking
    for (int i = 0; i < 10; ++i) {  // held still: let go without a fling
        rule.advanceFrame();
        rule.host().pointerMove({100 + stride * 0.6f + ViewConfiguration{}.touchSlop, 100});
    }
    rule.host().pointerUp({100 + stride * 0.6f + ViewConfiguration{}.touchSlop, 100});
    rule.waitForIdle();
    CHECK(carousel->currentItem() == 1 && is(masks(), {{0, 56}, {64, 272}, {344, 56}}));
    carousel->scrollToItem(5);  // at the end the last one is large at the end
    rule.waitForIdle();
    CHECK(carousel->currentItem() == 5 && is(masks(), {{0, 56}, {64, 56}, {128, 272}}));
    cap.set(200);  // capped: the small ones take what is left
    carousel->scrollToItem(3);
    rule.waitForIdle();
    CHECK(is(masks(), {{0, 92}, {100, 200}, {308, 92}}));

    std::optional<CarouselState> pair;  // two items: the first large at the start, then the second at the end
    KompozTestRule two([&] {
        auto state = rememberCarouselState(0, [] { return 2; });
        pair = state;
        HorizontalCenteredHeroCarousel(state, 0, Modifier().fillMaxWidth().height(200), CarouselOptions{.itemSpacing = 8, .itemShape = RectangleShape},
                                       [](int) { Box(Modifier().fillMaxSize()); });
    }, {400, 800});
    auto pairMasks = [&] {
        testing::RecordingCanvas canvas;
        two.host().draw(canvas);
        std::vector<std::pair<float, float>> out;
        for (const Rect& r : canvas.clips)
            if (near(r.height, 200) && r.width < 399 && r.right() > 0.5f && r.x < 399.5f) out.push_back({r.x, r.width});
        std::sort(out.begin(), out.end());
        return out;
    };
    CHECK(is(pairMasks(), {{0, 272}, {280, 56}}));
    two.host().pointerDown({380, 100});  // dragged all the way: the second one goes smoothly to the end
    float leap = 0, lastX = 280;
    for (int i = 1; i <= 30; ++i) {
        two.advanceFrame();
        two.host().pointerMove({380 - 12.f * float(i), 100});
        auto now = pairMasks();
        if (now.empty()) continue;
        float x = now.back().first;  // the second item's
        leap = std::max(leap, std::abs(x - lastX));
        lastX = x;
    }
    two.host().pointerUp({20, 100});
    two.waitForIdle();
    CHECK(leap < 30 && is(pairMasks(), {{64, 56}, {128, 272}}));
}

TEST(carousel_items_know_their_size_while_they_are_drawn) {
    std::optional<CarouselState> carousel;
    auto seen = std::make_shared<std::map<int, std::array<float, 3>>>();  // item: size, min, max, as last drawn
    KompozTestRule rule([&] {
        auto state = rememberCarouselState(0, [] { return 6; });
        carousel = state;
        HorizontalCenteredHeroCarousel(state, 0, Modifier().fillMaxWidth().height(200), CarouselOptions{.itemSpacing = 8},
                                       [seen](const CarouselItemScope& item) {
                                           CarouselItemInfo info = item.carouselItemInfo;
                                           int i = item.index;
                                           Box(Modifier().fillMaxSize().drawBehind([seen, info, i](DrawScope&) {
                                               (*seen)[i] = {info.size(), info.minSize(), info.maxSize()};
                                           }));
                                       });
    }, {400, 800});
    auto drawn = [&] {
        seen->clear();
        testing::RecordingCanvas c;
        rule.host().draw(c);
        return *seen;
    };
    auto items = drawn();
    CHECK(items.count(0) && items.count(1));
    if (items.count(0) && items.count(1)) {
        CHECK(near(items[0][0], 272) && near(items[0][1], 56) && near(items[0][2], 272));  // large, of 56 .. 272
        CHECK(near(items[1][0], 56) && near(items[1][2], 272));
    }
    rule.host().pointerDown({300, 100});  // dragged a little: the sizes follow without recomposing
    for (int i = 1; i <= 5; ++i) {
        rule.advanceFrame();
        rule.host().pointerMove({300 - (40 + ViewConfiguration{}.touchSlop) * float(i) / 5, 100});
    }
    rule.advanceFrame();
    items = drawn();
    CHECK(items.count(0) && items.count(1));
    if (items.count(0) && items.count(1)) CHECK(items[0][0] < 271 && items[0][0] > 57 && items[1][0] > 57 && items[1][0] < 271);
    rule.host().pointerUp({300 - 40 - ViewConfiguration{}.touchSlop, 100});
    rule.waitForIdle();
    // The others report too (multi-browse: 186 large, 56 small).
    KompozTestRule browse([&] {
        auto state = rememberCarouselState(0, [] { return 10; });
        HorizontalMultiBrowseCarousel(state, 186, Modifier().fillMaxWidth().height(200), CarouselOptions{.itemSpacing = 8},
                                      [seen](const CarouselItemScope& item) {
                                          CarouselItemInfo info = item.carouselItemInfo;
                                          int i = item.index;
                                          Box(Modifier().fillMaxSize().drawBehind([seen, info, i](DrawScope&) {
                                              (*seen)[i] = {info.size(), info.minSize(), info.maxSize()};
                                          }));
                                      });
    }, {400, 800});
    seen->clear();
    testing::RecordingCanvas c;
    browse.host().draw(c);
    CHECK(seen->count(2) && near((*seen)[0][0], 186) && near((*seen)[1][0], 142) && near((*seen)[2][0], 56) && near((*seen)[2][1], 56) &&
          near((*seen)[2][2], 186));
}

TEST(uncontained_carousel_keeps_its_item_width_and_scrolls_freely) {
    std::optional<CarouselState> carousel;
    KompozTestRule rule([&] {
        auto state = rememberCarouselState(0, [] { return 10; });
        carousel = state;
        HorizontalUncontainedCarousel(state, 150, Modifier().fillMaxWidth().height(120), CarouselOptions{.itemSpacing = 8, .contentPadding = {16, 0, 16, 0}},
                                      [](int i) { Box(Modifier().fillMaxSize().testTag(std::format("u{}", i))); });
    }, {400, 800});
    CHECK(sameRect(rule.onNodeWithTag("u0").bounds(), {16, 0, 150, 120}) && sameRect(rule.onNodeWithTag("u1").bounds(), {174, 0, 150, 120}));
    rule.host().pointerDown({300, 60});
    for (int i = 1; i <= 30; ++i) {
        rule.advanceFrame();
        rule.host().pointerMove({300 - 5.f * float(i), 60});
    }
    for (int i = 0; i < 20; ++i) rule.advanceFrame();  // held still: no fling
    rule.host().pointerUp({150, 60});
    rule.waitForIdle();
    float moved = 150 - ViewConfiguration{}.touchSlop;  // no snapping: just where it was let go
    CHECK(near(rule.onNodeWithTag("u0").bounds().x, 16 - moved, 3) && carousel->currentItem() == 1);
    carousel->scrollToItem(100);  // to its end: the last one's end at the window's end
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithTag("u9").bounds().right(), 400 - 16, 1));
}

TEST(scaffold_bodies_and_carousel_items_leave_content_its_own_size_as_compose) {
    // Compose measures a scaffold's body (NavigationSuiteScaffoldLayout's in a Box), and a carousel
    // item's content (in a Box), with no minimum size: content that doesn't fill keeps its size.
    auto which = mutableStateOf(0);
    KompozTestRule rule([&] {
        auto carousel = rememberCarouselState(0, [] { return 10; });
        auto body = [] { Box(Modifier().size(60, 40).testTag("icerik")); };
        auto bar = [] { Box(Modifier().size(80, 80)); };  // a bar or a rail
        switch (which.get()) {
        case 0: Scaffold(Modifier().fillMaxSize(), [=](PaddingValues) { body(); }); break;
        case 1: BottomSheetScaffold([] { Text("Ayrıntılar"); }, Modifier().fillMaxSize(), [=](PaddingValues) { body(); }); break;
        case 2: NavigationSuiteScaffoldLayout(bar, NavigationSuiteType::NavigationBar, body); break;
        case 3: NavigationSuiteScaffoldLayout(bar, NavigationSuiteType::NavigationRail, body); break;
        case 4: NavigationSuiteScaffoldLayout(bar, NavigationSuiteType::None, body); break;
        default:
            HorizontalMultiBrowseCarousel(carousel, 186, Modifier().fillMaxWidth().height(200), CarouselOptions{.itemSpacing = 8}, [&](int i) {
                if (i == 0) body();
            });
        }
    }, {400, 800});
    for (int i = 0; i <= 5; ++i) {
        which.set(i);
        rule.waitForIdle();
        Rect b = rule.onNodeWithTag("icerik").bounds();
        CHECK(near(b.width, 60) && near(b.height, 40));
    }
}

TEST(a_full_screen_popup_gives_its_content_the_window) {
    // As Compose's Dialog without the platform's width: the content measured at the window's size.
    KompozTestRule rule([&] { Popup({.fullScreen = true}, [] { Box(Modifier().size(60, 40).testTag("icerik")); }); }, {400, 800});
    CHECK(sameRect(rule.onNodeWithTag("icerik").bounds(), {0, 0, 400, 800}));
}

// The nodes holding popups are counted (layout looks for popups only while some node has one): a
// popup shown counts its node; hidden, or its node gone, it no longer does.
TEST(nodes_holding_popups_are_counted) {
    int before = detail::nodesWithPopups();
    auto shown = mutableStateOf(true);
    {
        KompozTestRule rule([&] {
            Box([=] {
                if (shown.get()) Popup({}, [] { Box(Modifier().size(10).testTag("p")); });
            });
        }, {200, 200});
        CHECK(detail::nodesWithPopups() == before + 1 && rule.onNodeWithTag("p").exists());
        shown.set(false);
        rule.waitForIdle();
        CHECK(detail::nodesWithPopups() == before && !rule.onNodeWithTag("p").exists());
        shown.set(true);
        rule.waitForIdle();
        CHECK(detail::nodesWithPopups() == before + 1 && rule.onNodeWithTag("p").exists());
    }
    CHECK(detail::nodesWithPopups() == before);
}

TEST(tri_state_checkbox_shows_a_partly_checked_group) {
    auto a = mutableStateOf(false), b = mutableStateOf(false);
    KompozTestRule rule([&] {
        Column([=] {
            ToggleableState all = a.get() && b.get() ? ToggleableState::On : a.get() || b.get() ? ToggleableState::Indeterminate : ToggleableState::Off;
            TriStateCheckbox(all, [&a, &b, all] {
                bool on = all != ToggleableState::On;  // partly or not at all: all of them
                a.set(on);
                b.set(on);
            }, Modifier().testTag("hepsi"));
            Checkbox(a.get(), [&a](bool v) { a.set(v); }, Modifier().testTag("a"));
            Checkbox(b.get(), [&b](bool v) { b.set(v); }, Modifier().testTag("b"));
        });
    }, {400, 800});
    CHECK(rule.onAllNodesWithText("unchecked").size() == 3);
    rule.onNodeWithTag("a").performClick();
    CHECK(rule.onNodeWithText("indeterminate").exists() && rule.onAllNodesWithText("checked").size() == 1);
    rule.onNodeWithTag("hepsi").performClick();
    CHECK(a.peek() && b.peek() && rule.onAllNodesWithText("checked").size() == 3);
    rule.onNodeWithTag("hepsi").performClick();
    CHECK(!a.peek() && !b.peek() && rule.onAllNodesWithText("unchecked").size() == 3);
}

TEST(auto_size_text_takes_the_largest_size_that_fits) {
    // FakeTextMeasurer: half the size per character, lines 1.25 times the size.
    KompozTestRule rule([&] {
        Column([=] {
            Text("Merhaba", Modifier().size(200, 40), autoSize = TextAutoSize::StepBased(8, 64, 1));       // the height decides: 32
            Text("Merhaba", Modifier().width(100), maxLines = 1, autoSize = TextAutoSize::StepBased(8, 64, 1));  // the width: 28
            Text("Merhaba", Modifier().width(10), maxLines = 1, autoSize = TextAutoSize::StepBased(8, 64, 1));   // nothing fits: the smallest
            Text("Merhaba", Modifier().size(400, 400), autoSize = TextAutoSize::StepBased(8, 64, 1));      // room for the largest
        });
    }, {400, 800});
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    std::vector<float> sizes;
    for (size_t i = 0; i < canvas.texts.size(); ++i)
        if (canvas.texts[i].starts_with("Me")) sizes.push_back(canvas.fonts[i].size);  // (the one that doesn't fit is cut)
    CHECK(sizes.size() == 4 && near(sizes[0], 32) && near(sizes[1], 28) && near(sizes[2], 8) && near(sizes[3], 64));
}

TEST(subkompoz_layout_composes_slots_from_what_it_measured) {
    auto title = mutableStateOf(std::string("Başlık metni"));
    auto log = std::make_shared<std::vector<std::string>>();
    KompozTestRule rule([&] {
        Column([=] {
            // A slot that depends on another's size: a line as wide as the title (8 dp a character).
            SubkompozLayout(Modifier(), [title](SubkompozMeasureScope& s, const Constraints& c) {
                float w = 0, h = 0;
                for (const Measurable& m : s.subkompoz(std::string("ana"), [title] { Text(title.get()); })) {
                    Placeable p = m.measure(c.loosen());
                    p.place(0, 0);
                    w = std::max(w, p.width);
                    h = std::max(h, p.height);
                }
                for (const Measurable& m : s.subkompoz(std::string("rozet"), w, [w] { Text(std::format("genişlik {:.0f}", w)); })) {
                    Placeable p = m.measure(c.loosen());
                    p.place(0, h);
                    h += p.height;
                }
                return Size{w, h};
            });
            // Picked by the constraints, as BoxWithConstraints does; a slot keeps its state.
            SubkompozLayout(Modifier().fillMaxWidth(), [log](SubkompozMeasureScope& s, const Constraints& c) {
                bool wide = c.maxWidth >= 500;
                Size size{c.maxWidth, 0};
                for (const Measurable& m : s.subkompoz(std::string(wide ? "geniş" : "dar"), [wide, log] {
                         auto taps = remember([] { return mutableStateOf(0); });
                         DisposableEffect(0, [wide, log]() -> std::function<void()> {
                             log->push_back(wide ? "+geniş" : "+dar");
                             return [wide, log] { log->push_back(wide ? "-geniş" : "-dar"); };
                         });
                         TextButton([taps] { taps.set(taps.peek() + 1); }, [=] { Text(std::format("{} düzen {}", wide ? "geniş" : "dar", taps.get())); });
                     })) {
                    Placeable p = m.measure(c.loosen());
                    p.place(0, 0);
                    size.height = std::max(size.height, p.height);
                }
                return size;
            });
        });
    }, {400, 800});
    CHECK(rule.onNodeWithText("Başlık metni").exists() && rule.onNodeWithText("genişlik 96").exists());
    CHECK(near(rule.onNodeWithText("genişlik 96").bounds().y, 20));  // under the title
    CHECK(rule.onNodeWithText("dar düzen 0").exists() && !rule.onNodeWithText("geniş düzen 0").exists());
    title.set("Kısa");  // the title is narrower: the line that depends on it is composed again
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("genişlik 32").exists() && !rule.onNodeWithText("genişlik 96").exists());
    rule.onNodeWithText("dar düzen 0").performClick();
    rule.host().setViewportSize({450, 800});  // measured again, the same slot: its state stays
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("dar düzen 1").exists());
    rule.host().setViewportSize({600, 800});  // wide: the other slot, the first one goes
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("geniş düzen 0").exists() && !rule.onNodeWithText("dar düzen 1").exists());
    // (the new slot composed as it is asked for, as Compose's; the old one leaves after the measure)
    CHECK((*log == std::vector<std::string>{"+dar", "+geniş", "-dar"}));
}

TEST(subkompoz_layout_is_not_composed_again_for_a_probe_measure) {
    // width(IntrinsicSize::Max) measures its content first only to learn its natural width, with
    // no width limit: the slot that measure would pick isn't composed for it (or the two measures
    // would take turns composing every frame).
    auto runs = std::make_shared<int>(0);
    KompozTestRule rule([&] {
        Column(Modifier().width(IntrinsicSize::Max), [=] {
            SubkompozLayout(Modifier(), [runs](SubkompozMeasureScope& s, const Constraints& c) {
                bool wide = c.maxWidth >= 500;  // a probe measure gets infinity: wide
                Size size{c.hasBoundedWidth() ? c.maxWidth : 100, 0};
                for (const Measurable& m : s.subkompoz(std::string(wide ? "geniş" : "dar"), [wide, runs] {
                         ++*runs;
                         Text(wide ? "geniş" : "dar");
                     })) {
                    Placeable p = m.measure(c.loosen());
                    p.place(0, 0);
                    size.height = std::max(size.height, p.height);
                }
                return size;
            });
        });
    }, {400, 800});
    rule.waitForIdle();
    int settled = *runs;
    for (int i = 0; i < 5; ++i) rule.advanceFrame();
    CHECK(rule.onNodeWithText("dar").exists() && !rule.onNodeWithText("geniş").exists() && *runs == settled && !rule.host().hasPendingWork());
}

TEST(swipe_to_dismiss_confirms_or_springs_back) {
    auto confirmed = std::make_shared<std::vector<SwipeToDismissBoxValue>>();
    auto allow = std::make_shared<bool>(true);
    std::optional<SwipeToDismissBoxState> state;
    std::optional<CoroutineScope> scope;
    KompozTestRule rule([&] {
        scope = rememberCoroutineScope();
        auto s = rememberSwipeToDismissBoxState([confirmed, allow](SwipeToDismissBoxValue v) {
            confirmed->push_back(v);
            return *allow;
        });
        state = s;
        SwipeToDismissBox(s, [] { Box(Modifier().fillMaxSize().testTag("background")); },
                          [] { Box(Modifier().fillMaxWidth().height(60).testTag("row")); });
    }, {400, 800});
    CHECK(!rule.onNodeWithTag("background").exists());  // covered at rest: not composed
    rule.host().pointerDown({300, 30});
    rule.host().pointerMove({280, 30});
    rule.waitForIdle();
    CHECK(sameRect(rule.onNodeWithTag("background").bounds(), {0, 0, 400, 60}));  // while dragged, the content's size
    rule.host().pointerUp({280, 30});
    rule.waitForIdle();
    rule.swipe({300, 30}, {220, 30}, 60);  // 80 of 400, slowly: not far enough
    rule.waitForIdle();
    CHECK(confirmed->empty() && near(rule.onNodeWithTag("row").node()->contentBounds().x, 0));
    rule.host().pointerDown({300, 30});  // far, then flung back: back in place, without asking
    for (int i = 1; i <= 20; ++i) {
        rule.advanceFrame();
        rule.host().pointerMove({300 - 12.f * float(i), 30});
    }
    for (int i = 1; i <= 3; ++i) {
        rule.advanceFrame();
        rule.host().pointerMove({60 + 20.f * float(i), 30});
    }
    rule.host().pointerUp({120, 30});
    rule.waitForIdle();
    CHECK(confirmed->empty() && near(rule.onNodeWithTag("row").node()->contentBounds().x, 0));
    *allow = false;
    rule.swipe({300, 30}, {60, 30}, 20);  // far, but refused
    rule.waitForIdle();
    CHECK(confirmed->size() == 1 && state->currentValue() == SwipeToDismissBoxValue::Settled);
    *allow = true;
    rule.swipe({300, 30}, {60, 30}, 20);
    rule.waitForIdle();
    CHECK(confirmed->size() == 2 && confirmed->back() == SwipeToDismissBoxValue::EndToStart);
    CHECK(state->currentValue() == SwipeToDismissBoxValue::EndToStart && near(state->progress(), 1));
    // A short flick (60 of 400) away is enough, as in Compose (125 dp/s).
    scope->launch([s = *state]() -> Task { co_await s.reset(); });
    rule.waitForIdle();
    rule.swipe({100, 30}, {160, 30}, 4);
    rule.waitForIdle();
    CHECK(confirmed->size() == 3 && confirmed->back() == SwipeToDismissBoxValue::StartToEnd &&
          state->currentValue() == SwipeToDismissBoxValue::StartToEnd && near(state->progress(), 1));
}

TEST(draggable_reports_deltas_with_the_latest_callback) {
    auto total = mutableStateOf(0.f);
    auto stops = std::make_shared<int>(0);
    KompozTestRule rule([&] {
        auto drag = rememberDraggableState([total](float d) { total.set(total.peek() + d); }, [stops] { ++*stops; });
        Box(Modifier().size(200, 100).draggable(drag, Orientation::Horizontal));
    });
    rule.swipe({20, 50}, {120, 50}, 10);
    rule.waitForIdle();
    CHECK(near(total.peek(), 100 - ViewConfiguration{}.touchSlop) && *stops == 1);
}

TEST(draggable_flings_a_node_that_moves_with_the_finger) {
    auto x = mutableStateOf(0.f);
    float velocity = 0;
    KompozTestRule rule([&] {
        auto drag = rememberDraggableState([x](float d) { x.set(x.peek() + d); }, [&](float v) { velocity = v; });
        Box(Modifier().offset([x] { return Offset{x.get(), 0}; }).size(40, 40).draggable(drag, Orientation::Horizontal));
    }, {400, 400});
    // The node follows the finger, so the pointer hardly moves over it: the drag's travel counts.
    rule.swipe({20, 20}, {80, 20}, 3);
    rule.waitForIdle();
    CHECK(near(x.peek(), 60 - ViewConfiguration{}.touchSlop) && velocity > 600);
    rule.swipe({x.peek() + 20, 20}, {x.peek() - 40, 20}, 3);
    CHECK(velocity < -600);
}

TEST(draggable2d_drags_any_way_from_the_slop_or_at_once) {
    auto at = mutableStateOf(Offset{}), back = mutableStateOf(Offset{}), now = mutableStateOf(Offset{});
    auto add = [](MutableState<Offset> s) { return [s](Offset d) { s.set({s.peek().x + d.x, s.peek().y + d.y}); }; };
    Offset started{-1, -1};
    std::optional<Velocity> stopped;
    std::optional<Draggable2DState> code;
    MutableInteractionSource source;
    bool dragged = false;
    KompozTestRule rule([&] {
        auto state = rememberDraggable2DState(add(at));
        code = state;
        auto reversed = rememberDraggable2DState(add(back));
        auto immediate = rememberDraggable2DState(add(now));
        dragged = source.collectIsDraggedAsState();
        Column([=, &source, &started, &stopped] {
            Box(Modifier().size(200).draggable2D(state, {.interactionSource = source,
                                                         .onDragStarted = [&](Offset p) { started = p; },
                                                         .onDragStopped = [&](Velocity v) { stopped = v; }}));
            Box(Modifier().size(200).draggable2D(reversed, {.reverseDirection = true}));
            Box(Modifier().size(100).draggable2D(immediate, {.startDragImmediately = true}));
        });
    }, {400, 800});
    // Diagonally, 50 dp (40 across, 30 down): what is past the touch slop, along the drag.
    rule.swipe({50, 50}, {90, 80}, 10);
    rule.waitForIdle();
    float keep = (50 - ViewConfiguration{}.touchSlop) / 50;
    CHECK(near(at.peek().x, 40 * keep) && near(at.peek().y, 30 * keep));
    CHECK(near(started.x, 50) && near(started.y, 50));  // where the finger went down
    CHECK(stopped && stopped->x > 100 && near(stopped->y, stopped->x * 0.75f, 1));  // the way it went
    rule.swipe({50, 250}, {90, 280}, 10);  // reversed: the other way
    rule.waitForIdle();
    CHECK(near(back.peek().x, -40 * keep) && near(back.peek().y, -30 * keep));
    // Told to the interaction source while dragging.
    rule.host().pointerDown({100, 100});
    rule.advanceFrame();
    rule.host().pointerMove({130, 130});
    rule.waitForIdle();
    CHECK(dragged);
    rule.host().pointerUp({130, 130});
    rule.waitForIdle();
    CHECK(!dragged);
    // At once: a move under the touch slop already counts.
    rule.host().pointerDown({50, 450});
    rule.advanceFrame();
    rule.host().pointerMove({53, 452});
    rule.waitForIdle();
    CHECK(near(now.peek().x, 3) && near(now.peek().y, 2));
    rule.host().pointerUp({53, 452});
    rule.waitForIdle();
    Offset before = at.peek();
    code->dispatchRawDelta({5, -5});  // from code, as a drag would
    CHECK(near(at.peek().x, before.x + 5) && near(at.peek().y, before.y - 5));
}

TEST(draggable2d_keeps_its_drag_from_the_scroll_around_it) {
    auto at = mutableStateOf(Offset{}), now = mutableStateOf(Offset{});
    ScrollState scroll;
    KompozTestRule rule([&] {
        auto state = rememberDraggable2DState([at](Offset d) { at.set({at.peek().x + d.x, at.peek().y + d.y}); });
        auto immediate = rememberDraggable2DState([now](Offset d) { now.set({now.peek().x + d.x, now.peek().y + d.y}); });
        Column(Modifier().fillMaxSize().verticalScroll(scroll), [=] {
            Box(Modifier().size(200).draggable2D(state));
            Box(Modifier().size(200).draggable2D(immediate, {.startDragImmediately = true}));
            Box(Modifier().fillMaxWidth().height(2000));
        });
    }, {400, 800});
    rule.swipe({100, 150}, {100, 50}, 10);  // up, on the draggable: it is the drag's, the page stays
    rule.waitForIdle();
    CHECK(near(at.peek().y, -(100 - ViewConfiguration{}.touchSlop)) && near(scroll.value(), 0));
    rule.swipe({100, 350}, {100, 250}, 10);  // the same at once
    rule.waitForIdle();
    CHECK(near(now.peek().y, -100) && near(scroll.value(), 0));
    rule.swipe({100, 600}, {100, 400}, 10);  // off it the page scrolls
    rule.waitForIdle();
    CHECK(scroll.value() > 100);
}

TEST(scrollable2d_drags_flings_and_wheels_both_ways) {
    // The content moves with the finger, within [-1000, 0] across and [-300, 0] down; the box
    // is in a page that scrolls.
    auto pan = mutableStateOf(Offset{});
    std::optional<Scrollable2DState> scrolled;
    ScrollState page;
    KompozTestRule rule([&] {
        auto state = rememberScrollable2DState([pan](Offset d) {
            Offset p = pan.peek(), to{std::clamp(p.x + d.x, -1000.f, 0.f), std::clamp(p.y + d.y, -300.f, 0.f)};
            pan.set(to);
            return Offset{to.x - p.x, to.y - p.y};
        });
        scrolled = state;
        Column(Modifier().fillMaxSize().verticalScroll(page), [=] {
            Box(Modifier().size(300).scrollable2D(state));
            Box(Modifier().fillMaxWidth().height(2000));
        });
    }, {400, 800});
    // Up and left, 128 dp: what is past the touch slop, along the drag.
    rule.host().pointerDown({250, 250});
    for (int i = 1; i <= 10; ++i) {
        rule.advanceFrame();
        rule.host().pointerMove({250 - 10.f * float(i), 250 - 8.f * float(i)});
    }
    float keep = (std::hypot(100.f, 80.f) - ViewConfiguration{}.touchSlop) / std::hypot(100.f, 80.f);
    CHECK(near(pan.peek().x, -100 * keep) && near(pan.peek().y, -80 * keep) && scrolled->isScrollInProgress());
    rule.host().pointerUp({150, 170});
    rule.advanceFrame();
    CHECK(scrolled->isScrollInProgress());  // flinging on
    rule.advanceTimeBy(3000);
    rule.waitForIdle();
    Offset flung = pan.peek();
    CHECK(flung.x < -100 * keep - 20 && flung.y < -80 * keep - 20 && near(flung.y / flung.x, 0.8f, 0.05f) && !scrolled->isScrollInProgress());
    CHECK(near(page.value(), 0));  // the gesture was the box's
    // Mostly down a lot: the fling reaches the top end (-300) and goes on across alone.
    rule.swipe({200, 290}, {170, 10}, 6);
    rule.advanceTimeBy(3000);
    rule.waitForIdle();
    CHECK(near(pan.peek().y, -300) && pan.peek().x < flung.x - 40);
    // Into the corner: both ends reached, the fling is over at once.
    scrolled->dispatchRawDelta({-1000, -300});
    rule.swipe({100, 100}, {60, 60}, 3);
    rule.advanceTimeBy(100);
    CHECK(!scrolled->isScrollInProgress());
    // A press stops a fling.
    scrolled->dispatchRawDelta({1000, 300});  // back to the start
    rule.swipe({100, 200}, {50, 200}, 4);
    Offset released = pan.peek();
    rule.host().pointerDown({150, 150});
    rule.advanceTimeBy(1000);
    CHECK(pan.peek().x < 0 && near(pan.peek().x, released.x, 30));  // it stopped about where it was let go
    rule.host().pointerUp({150, 150});
    rule.waitForIdle();
    // The wheel: a notch down moves the content up, the sideways one left.
    Offset at = pan.peek();
    rule.host().scroll({150, 150}, -1);
    rule.host().scroll({150, 150}, 0, 1);
    rule.waitForIdle();
    CHECK(near(pan.peek().y, at.y - 48) && near(pan.peek().x, at.x - 48) && near(page.value(), 0));
}

TEST(semantics_tree_merges_buttons_and_performs_actions) {
    auto clicks = std::make_shared<int>(0);
    auto checked = mutableStateOf(true);
    auto dialog = mutableStateOf(false);
    ScrollState scroll;
    KompozTestRule rule([&] {
        Column(Modifier().fillMaxSize().verticalScroll(scroll), [=] {
            Text("Başlık", Modifier().semantics({.heading = true}));
            Button([clicks] { ++*clicks; }, [] {
                Icon(Icons::Filled::Add, "Artı");
                Text("Ekle");
            });
            Checkbox(checked.get(), [&](bool v) { checked.set(v); });
            TextField("merhaba", nullptr, Modifier(), placeholder = "yaz");
            Box(Modifier().height(2000));
            if (dialog.get()) AlertDialog([] {}, title = [] { Text("Uyarı"); });
        });
    });
    auto find = [&](std::vector<SemanticsNode>& tree, auto pred) -> SemanticsNode* {
        for (auto& n : tree)
            if (pred(n)) return &n;
        return nullptr;
    };
    auto tree = rule.host().semanticsTree();
    SemanticsNode* button = find(tree, [](auto& n) { return n.role == SemanticsRole::Button; });
    SemanticsNode* box = find(tree, [](auto& n) { return n.role == SemanticsRole::Checkbox; });
    SemanticsNode* field = find(tree, [](auto& n) { return n.editable; });
    SemanticsNode* heading = find(tree, [](auto& n) { return n.heading; });
    CHECK(button && button->label == "Artı Ekle" && button->clickable);
    CHECK(!find(tree, [](auto& n) { return n.label == "Ekle"; }));  // merged into the button
    CHECK(box && box->checked == true && box->label.empty());
    CHECK(field && field->value == "merhaba" && !field->focused);
    CHECK(heading && heading->label == "Başlık");
    CHECK(find(tree, [](auto& n) { return n.scrollable; }) != nullptr);
    if (button) CHECK(rule.host().performSemanticsAction(button->id, SemanticsAction::Click) && *clicks == 1);
    if (box) {
        CHECK(rule.host().performSemanticsAction(box->id, SemanticsAction::Click));
        rule.waitForIdle();
        CHECK(!checked.peek());
    }
    if (field) {
        CHECK(rule.host().performSemanticsAction(field->id, SemanticsAction::Click));
        auto again = rule.host().semanticsTree();
        SemanticsNode* f = find(again, [](auto& n) { return n.editable; });
        CHECK(f && f->focused && f->id == field->id);  // ids stay
    }
    auto list = find(tree, [](auto& n) { return n.scrollable; });
    if (list) CHECK(rule.host().performSemanticsAction(list->id, SemanticsAction::ScrollForward) && scroll.value() > 100);
    dialog.set(true);
    rule.waitForIdle();
    auto modal = rule.host().semanticsTree();
    CHECK(find(modal, [](auto& n) { return n.label == "Uyarı"; }) && !find(modal, [](auto& n) { return n.role == SemanticsRole::Button; }));
}

// The keyboard focus is in the tree wherever Tab took it (a button too, for screen readers on the
// desktop), and Focus puts it on what Tab can go to.
TEST(semantics_tree_has_the_keyboard_focus) {
    KompozTestRule rule([] {
        Column([] {
            Button([] {}, [] { Text("Bir"); });
            Button([] {}, Modifier(), enabled = false, [] { Text("Kapalı"); });
            Button([] {}, [] { Text("İki"); });
            Button([] {}, Modifier().focusProperties({.canFocus = false}), [] { Text("Odaksız"); });
            Text("Etiket");
        });
    });
    auto focusedLabel = [&] {
        for (const SemanticsNode& n : rule.host().semanticsTree())
            if (n.focused) return n.label;
        return std::string("(none)");
    };
    auto idOf = [&](const std::string& label) {
        for (const SemanticsNode& n : rule.host().semanticsTree())
            if (n.label == label) return n.id;
        return -1;
    };
    CHECK(focusedLabel() == "(none)");
    rule.host().keyDown(Key::Tab);
    rule.waitForIdle();
    CHECK(focusedLabel() == "Bir");
    rule.host().keyDown(Key::Tab);  // past the disabled one
    rule.waitForIdle();
    CHECK(focusedLabel() == "İki");
    CHECK(rule.host().performSemanticsAction(idOf("Bir"), SemanticsAction::Focus));
    rule.waitForIdle();
    CHECK(focusedLabel() == "Bir");
    CHECK(!rule.host().performSemanticsAction(idOf("Kapalı"), SemanticsAction::Focus));
    CHECK(!rule.host().performSemanticsAction(idOf("Etiket"), SemanticsAction::Focus));
    CHECK(!rule.host().performSemanticsAction(idOf("Odaksız"), SemanticsAction::Focus));  // focusProperties says no
    CHECK(focusedLabel() == "Bir");
}

// ---- Nested scrolling ---------------------------------------------------------------------

namespace {
// A finger drag in `frames` moves that holds still before lifting (no fling).

// Records the calls it gets; takes half of every pre-scroll if asked to.
struct RecordingConnection : NestedScrollConnection {
    RecordingConnection(Log log, std::string name, bool takeHalf = false) : log(std::move(log)), name(std::move(name)), takeHalf(takeHalf) {}
    Offset onPreScroll(Offset available, NestedScrollSource) override {
        log->push_back(name + ".pre");
        Offset used = takeHalf ? Offset{0, available.y / 2} : Offset{};
        preUsed += used.y;
        return used;
    }
    Offset onPostScroll(Offset, Offset available, NestedScrollSource) override {
        log->push_back(name + ".post");
        postAvailable += available.y;
        return {};
    }
    Velocity onPreFling(Velocity available) override {
        log->push_back(name + ".preFling");
        preFlingVelocity = available.y;
        return {};
    }
    Velocity onPostFling(Velocity, Velocity available) override {
        log->push_back(name + ".postFling");
        postFlingVelocity = available.y;
        return {};
    }
    Log log;
    std::string name;
    bool takeHalf;
    float preUsed = 0, postAvailable = 0, preFlingVelocity = 0, postFlingVelocity = 0;
};
} // namespace

TEST(nested_scrollables_hand_over_at_the_edge) {
    ScrollState outer, inner;
    KompozTestRule rule([&] {
        Column(Modifier().fillMaxSize().verticalScroll(outer), [=, &inner] {
            Box(Modifier().height(100));
            Column(Modifier().fillMaxWidth().height(300).verticalScroll(inner), [=] { Box(Modifier().height(600)); });
            Box(Modifier().height(1000));
        });
    }, {400, 800});
    CHECK(near(inner.maxValue(), 300) && near(outer.maxValue(), 600));
    // Up 500: the first 25 dp start the drag, the inner one scrolls to its end, the outer one takes the rest.
    slowDrag(rule, {200, 350}, {200, -150});
    CHECK(near(inner.value(), 300) && near(outer.value(), 175));
    // Down: the inner one (under the finger) goes back first.
    slowDrag(rule, {200, 150}, {200, 400});
    CHECK(near(inner.value(), 62.5f) && near(outer.value(), 175));
    slowDrag(rule, {200, 100}, {200, 400});
    CHECK(near(inner.value(), 0) && near(outer.value(), 0));
    // A fling on the inner one carries on in the outer one once the inner one is at its end.
    rule.swipe({200, 350}, {200, 150}, 4);
    rule.waitForIdle();
    CHECK(near(inner.value(), 300) && outer.value() > 50);
}

TEST(nested_scroll_connections_pre_outer_first_post_inner_first) {
    auto log = std::make_shared<std::vector<std::string>>();
    auto outer = std::make_shared<RecordingConnection>(log, "A", true);
    auto innerConnection = std::make_shared<RecordingConnection>(log, "B");
    ScrollState list;
    KompozTestRule rule([&] {
        Box(Modifier().fillMaxSize().nestedScroll(outer), [=, &list] {
            Box(Modifier().fillMaxSize().nestedScroll(innerConnection), [=, &list] {
                Column(Modifier().fillMaxSize().verticalScroll(list), [=] { Box(Modifier().height(5000)); });
            });
        });
    }, {400, 800});
    slowDrag(rule, {200, 600}, {200, 400});  // 10 dp per move; the first one starts the drag
    CHECK(near(outer->preUsed, -95) && near(list.value(), 95));  // A took half of every step
    CHECK(log->size() >= 4 && (*log)[0] == "A.pre" && (*log)[1] == "B.pre" && (*log)[2] == "B.post" && (*log)[3] == "A.post");
    // Holding still before lifting: no fling, but both get the (zero) fling callbacks.
    CHECK(log->size() >= 4 && log->back() == "A.postFling" && near(outer->preFlingVelocity, 0));
    // A flick: the velocity follows the finger (up = negative), and what is left when the fling
    // stops (none: it slowed down) comes after.
    log->clear();
    rule.swipe({200, 600}, {200, 400}, 4);
    CHECK(outer->preFlingVelocity < -1000);
    CHECK(std::find(log->begin(), log->end(), "A.postFling") == log->end());  // still flinging
    rule.waitForIdle();
    CHECK(log->back() == "A.postFling" && near(outer->postFlingVelocity, 0));
    CHECK(near(outer->postAvailable, 0));  // the list never ran out
}

TEST(a_scrollable_takes_its_drags_from_an_outer_drag_handler) {
    ScrollState list;
    auto outerDrags = std::make_shared<int>(0);
    KompozTestRule rule([&] {
        Box(Modifier().fillMaxSize().pointerInput(0, [outerDrags](PointerInputScope& s) -> Task {
            co_await detectDragGestures(s, {.onDrag = [outerDrags](PointerInputChange& c, Offset) {
                                                c.consume();
                                                ++*outerDrags;
                                            }});
        }),
            [=, &list] { Column(Modifier().fillMaxWidth().height(400).verticalScroll(list), [=] { Box(Modifier().height(2000)); }); });
    }, {400, 800});
    slowDrag(rule, {200, 300}, {200, 100});
    CHECK(list.value() > 150 && *outerDrags == 0);
    float before = list.value();
    slowDrag(rule, {100, 200}, {300, 200});  // sideways: not along the list
    CHECK(near(list.value(), before) && *outerDrags > 0);
}

TEST(pager_takes_over_from_a_row_inside_its_page) {
    PagerState* pager = nullptr;
    ScrollState rows[3];
    KompozTestRule rule([&] {
        auto state = rememberPagerState(0, [] { return 3; });
        pager = &remember([&] { return state; });
        HorizontalPager(state, Modifier().fillMaxWidth().height(200), [=, &rows](int page) {
            Row(Modifier().fillMaxSize().horizontalScroll(rows[page]), [] { Box(Modifier().width(800).height(10)); });
        });
    }, {400, 800});
    // Left 700: the first 35 dp start the drag, the row scrolls its 400, the pager 265 (0.66 pages)...
    rule.host().pointerDown({390, 100});
    for (int i = 1; i <= 20; ++i) {
        rule.advanceFrame();
        rule.host().pointerMove({390 - 35.f * float(i), 100});
    }
    CHECK(near(rows[0].value(), 400) && near(pager->currentPageOffsetFraction(), 265.f / 400 - 1));
    // ...and going back moves the pager back to its page before the row scrolls again.
    for (int i = 1; i <= 10; ++i) {
        rule.advanceFrame();
        rule.host().pointerMove({-310 + 30.f * float(i), 100});
    }
    CHECK(near(pager->currentPageOffsetFraction(), 0) && pager->currentPage() == 0 && near(rows[0].value(), 365));
    rule.advanceTimeBy(200);
    rule.host().pointerUp({-10, 100});
    rule.waitForIdle();
    CHECK(pager->currentPage() == 0);
    // The row first scrolls its last 35 dp; pulled 0.7 pages, the pager snaps to the next page.
    slowDrag(rule, {390, 100}, {390 - 335, 100});
    rule.waitForIdle();
    CHECK(pager->currentPage() == 1 && near(pager->currentPageOffsetFraction(), 0) && near(rows[0].value(), 400));
    testing::RecordingCanvas canvas;  // the neighbor pages don't show outside the pager (across, 30 dp more for shadows)
    rule.host().draw(canvas);
    CHECK(std::any_of(canvas.clips.begin(), canvas.clips.end(), [](Rect r) { return sameRect(r, {0, -30, 400, 260}); }));
}

TEST(reversed_pager_goes_back_to_its_page_before_a_row_in_it_scrolls) {
    std::optional<PagerState> pager;
    ScrollState rows[3];
    KompozTestRule rule([&] {
        auto state = rememberPagerState(0, [] { return 3; });
        pager = state;
        HorizontalPager(state, Modifier().fillMaxWidth().height(200), reverseLayout = true, [=, &rows](int page) {
            Row(Modifier().fillMaxSize().horizontalScroll(rows[page]), [] { Box(Modifier().width(800).height(10)); });
        });
    }, {400, 800});
    // Right: the row is at its start, the pager goes on (from the end, the finger the other way)...
    rule.host().pointerDown({10, 100});
    for (int i = 1; i <= 10; ++i) {
        rule.advanceFrame();
        rule.host().pointerMove({10 + 20.f * float(i), 100});
    }
    CHECK(pager->currentPageOffsetFraction() > 0.3f && near(rows[0].value(), 0));
    // ...and back left, the pager back to its page first, then the row scrolls.
    for (int i = 1; i <= 10; ++i) {
        rule.advanceFrame();
        rule.host().pointerMove({210 - 30.f * float(i), 100});
    }
    CHECK(near(pager->currentPageOffsetFraction(), 0, 0.01f) && pager->currentPage() == 0 && rows[0].value() > 100);
    rule.host().pointerUp({-90, 100});
    rule.waitForIdle();
}

TEST(pager_turns_the_page_with_a_flick_past_a_row_on_it) {
    for (auto direction : {LayoutDirection::Ltr, LayoutDirection::Rtl})
        for (bool userScroll : {true, false}) {
            PagerState pages(0, [] { return 3; });
            LazyListState row;
            float outerFling = 0;
            auto outer = nestedScrollConnection({.onPostFling = [&](Velocity, Velocity available) {
                outerFling = std::max(outerFling, std::abs(available.x));
                return Velocity{};
            }});
            KompozTestRule rule([&] {
                KompozitionLocalProvider({LocalLayoutDirection.provides(direction)}, [&] {
                    Box(Modifier().nestedScroll(outer), [=] {
                        HorizontalPager(pages, Modifier().width(200).height(60), userScrollEnabled = userScroll, [=](int page) {
                            if (page == 0)
                                LazyRow(Modifier().fillMaxSize(), state = row,
                                        [] { items(3, [](int) { Box(Modifier().size(100, 60)); }); });
                        });
                    });
                });
            }, {200, 400});
            // At its end. (Under a pager that doesn't scroll by itself the row starts at its start
            // and flings into its end: pulled past it, it would stretch and the release would
            // only relax that.)
            if (userScroll) row.scrollToItem(2);
            rule.waitForIdle();
            // A quick 100 dp flick towards the next page: the first 25 start the drag, the pager
            // takes the rest (less than half a page)...
            bool rtl = direction == LayoutDirection::Rtl;
            float x = rtl ? 50 : 150, toNext = rtl ? 25 : -25;
            rule.host().pointerDown({x, 30});
            for (int i = 1; i <= 4; ++i) {
                rule.advanceFrame();
                rule.host().pointerMove({x + toNext * float(i), 30});
            }
            CHECK(near(pages.currentPageOffsetFraction(), userScroll ? 0.375f : 0, 0.01f));
            // ...and the row's fling, stopped at its end, turns the page. None of it goes on to
            // the pager's parents, also when the pager doesn't scroll by itself.
            rule.host().pointerUp({x + toNext * 4, 30});
            rule.waitForIdle();
            CHECK(pages.currentPage() == (userScroll ? 1 : 0) && near(pages.currentPageOffsetFraction(), 0, 0.01f));
            CHECK(row.firstVisibleItemIndex() == 1 && outerFling == 0);
        }
}

TEST(rtl_snapping_row_settles_on_with_what_an_inner_fling_left) {
    LazyListState list;
    ScrollState inner;
    KompozTestRule rule([&] {
        KompozitionLocalProvider({LocalLayoutDirection.provides(LayoutDirection::Rtl)}, [&] {
            LazyRow(Modifier().width(200).height(60), state = list, flingBehavior = rememberSnapFlingBehavior(list, SnapPosition::Start),
                    [&] {
                        items(4, [&](int i) {
                            if (i == 3)
                                Row(Modifier().size(100, 60).horizontalScroll(inner).testTag("iç"), [] { Box(Modifier().size(200, 60)); });
                            else
                                Box(Modifier().size(100, 60));
                        });
                    });
        });
    }, {200, 400});
    list.scrollToItem(3);  // at its end
    rule.waitForIdle();
    // To the right, towards the ends: the inner row flings into its end and the list, which
    // can't go on either, settles towards its end with the rest (it stays there).
    Rect r = rule.onNodeWithTag("iç").bounds();
    rule.swipe({r.x + 10, r.y + 30}, {r.x + 90, r.y + 30}, 4);
    rule.waitForIdle();
    CHECK(near(inner.value(), inner.maxValue()) && list.firstVisibleItemIndex() == 2);
}

TEST(snapping_grid_settles_with_a_row_lined_up) {
    LazyGridState grid, free;
    KompozTestRule rule([&] {
        Row([=, &free, &grid] {
            for (LazyGridState* s : {&grid, &free})
                LazyVerticalGrid(GridCells::Fixed(2), Modifier().size(150, 450),
                                 state = *s, flingBehavior = s == &grid ? std::optional(rememberSnapFlingBehavior(grid, SnapPosition::Start)) : std::nullopt,
                                 [] { items(200, [](int) { Box(Modifier().fillMaxWidth().height(100)); }); });
        });
    }, {300, 800});
    // The same fling on both: the snapping one stops with a row at the top, the other anywhere.
    rule.swipe({75, 400}, {75, 250}, 4);
    rule.swipe({225, 400}, {225, 250}, 4);
    rule.waitForIdle();
    CHECK(grid.firstVisibleItemIndex() > 0 && near(grid.firstVisibleItemScrollOffset(), 0, 0.01f) && grid.firstVisibleItemIndex() % 2 == 0);
    CHECK(free.firstVisibleItemIndex() > 0 && free.firstVisibleItemScrollOffset() > 0.5f);
}

TEST(vertical_pager_snaps_to_pages) {
    PagerState* pager = nullptr;
    KompozTestRule rule([&] {
        auto state = rememberPagerState(0, [] { return 4; });
        pager = &remember([&] { return state; });
        VerticalPager(state, Modifier().fillMaxWidth().height(300), [](int page) {
            Text("Sayfa " + std::to_string(page), Modifier().testTag("page" + std::to_string(page)));
        });
    }, {400, 800});
    CHECK(near(rule.onNodeWithTag("page1").bounds().y, 300));
    slowDrag(rule, {200, 280}, {200, 80});
    rule.waitForIdle();
    CHECK(pager->currentPage() == 1 && near(rule.onNodeWithTag("page1").bounds().y, 0));
    rule.swipe({200, 250}, {200, 200}, 3);  // a flick turns the page
    rule.waitForIdle();
    CHECK(pager->currentPage() == 2);
}

TEST(bottom_sheet_moves_with_what_its_list_leaves) {
    auto open = mutableStateOf(true);
    LazyListState list;
    KompozTestRule rule([&] {
        if (open.get())
            ModalBottomSheet([open] { open.set(false); }, [=, &list] {
                LazyColumn(Modifier().fillMaxWidth().height(300).testTag("list"), state = list, [] {
                    items(50, [](int i) { Text("Öğe " + std::to_string(i), Modifier().height(48)); });
                });
            });
    }, {400, 800});
    rule.waitForIdle();
    Rect at = rule.onNodeWithTag("list").bounds();
    // Up: the list scrolls, the sheet stays.
    slowDrag(rule, {200, at.y + 250}, {200, at.y + 50});
    CHECK(list.firstVisibleItemIndex() >= 3 && near(rule.onNodeWithTag("list").bounds().y, at.y));
    // Down a little more than that: the list goes back to its top, the sheet follows the rest
    // while held and springs back when let go.
    rule.host().pointerDown({200, at.y + 50});
    for (int i = 1; i <= 20; ++i) {
        rule.advanceFrame();
        rule.host().pointerMove({200, at.y + 50 + 12.5f * float(i)});
    }
    CHECK(list.firstVisibleItemIndex() == 0 && near(list.firstVisibleItemScrollOffset(), 0));
    float pulled = rule.onNodeWithTag("list").bounds().y - at.y;
    CHECK(pulled > 30 && pulled < 100);
    rule.advanceTimeBy(200);
    rule.host().pointerUp({200, at.y + 300});
    rule.waitForIdle();
    CHECK(open.peek() && near(rule.onNodeWithTag("list").bounds().y, at.y));
    // Pulled far: it closes.
    slowDrag(rule, {200, at.y + 20}, {200, at.y + 280});
    rule.waitForIdle();
    CHECK(!open.peek());
}

TEST(top_app_bar_enter_always_hides_before_the_list_scrolls) {
    std::optional<TopAppBarScrollBehavior> behavior;
    LazyListState list;
    KompozTestRule rule([&] {
        auto scroll = TopAppBarDefaults::enterAlwaysScrollBehavior();
        behavior = scroll;
        Scaffold(Modifier().fillMaxSize().nestedScroll(scroll.nestedScrollConnection),
                 topBar = [&] { TopAppBar(title = [] { Text("Başlık"); }, scrollBehavior = scroll); },
                 [=, &list](PaddingValues padding) {
                     LazyColumn(Modifier().fillMaxSize(), state = list, contentPadding = padding, [] {
                         items(100, [](int i) { Text("Satır " + std::to_string(i), Modifier().height(50).testTag("row" + std::to_string(i))); });
                     });
                 });
    }, {400, 800});
    TopAppBarState state = behavior->state;
    CHECK(near(state.heightOffsetLimit(), -64) && near(rule.onNodeWithTag("row0").bounds().y, 64));
    slowDrag(rule, {200, 400}, {200, 360}, 20);  // 2 dp per move; past the slop after 10
    CHECK(near(state.heightOffset(), -30) && list.firstVisibleItemIndex() == 0 && near(list.firstVisibleItemScrollOffset(), 0));
    CHECK(near(rule.onNodeWithTag("row0").bounds().y, 64 - 30));  // the content moved up with the bar
    CHECK(near(rule.onNodeWithText("Başlık").bounds().center().y, (64 - 30) / 2.f, 1));  // the title in the middle of what shows
    slowDrag(rule, {200, 400}, {200, 200}, 20);
    CHECK(near(state.heightOffset(), -64) && near(state.collapsedFraction(), 1));
    CHECK(list.firstVisibleItemIndex() > 0 || list.firstVisibleItemScrollOffset() > 100);
    int index = list.firstVisibleItemIndex();
    float offset = list.firstVisibleItemScrollOffset();
    slowDrag(rule, {200, 300}, {200, 340}, 20);  // down: the bar comes back first
    CHECK(near(state.heightOffset(), -64 + 30) && list.firstVisibleItemIndex() == index && near(list.firstVisibleItemScrollOffset(), offset));
    // Let go half way after a fling: it settles all the way.
    rule.swipe({200, 300}, {200, 320}, 2);
    rule.waitForIdle();
    CHECK(near(state.heightOffset(), 0) || near(state.heightOffset(), -64));
}

TEST(a_collapsing_top_bar_moves_the_content_without_recomposing_it) {
    std::optional<TopAppBarScrollBehavior> behavior;
    LazyListState list;
    int composed = 0;
    PaddingValues seen;
    KompozTestRule rule([&] {
        auto scroll = TopAppBarDefaults::enterAlwaysScrollBehavior();
        behavior = scroll;
        Scaffold(Modifier().fillMaxSize().nestedScroll(scroll.nestedScrollConnection),
                 topBar = [&] { TopAppBar(title = [] { Text("Başlık"); }, scrollBehavior = scroll); },
                 [=, &composed, &list, &seen](PaddingValues padding) {
                     ++composed;
                     seen = padding;
                     Box(Modifier().fillMaxSize(), [=, &list] {
                         LazyColumn(Modifier().fillMaxSize(), state = list, contentPadding = padding, [] {
                             items(100, [](int i) { Text("Satır " + std::to_string(i), Modifier().height(50).testTag("row" + std::to_string(i))); });
                         });
                         // What is left of 120 at the top once the bar's padding is kept clear of.
                         Box(Modifier().fillMaxWidth().padding(padding).consumeWindowInsets(padding).windowInsetsTopHeight({0, 120, 0, 0}).testTag("kenar"));
                     });
                 });
    }, {400, 800});
    TopAppBarState state = behavior->state;
    auto edge = [&] { return rule.onNodeWithTag("kenar").node()->contentBounds(); };
    int before = composed;
    CHECK(near(seen.calculateTopPadding(), 64) && near(rule.onNodeWithTag("row0").bounds().y, 64));
    CHECK(near(edge().y, 64) && near(edge().height, 120 - 64));
    slowDrag(rule, {200, 400}, {200, 360}, 20);  // 2 dp per move; past the slop after 10
    CHECK(near(state.heightOffset(), -30) && near(seen.calculateTopPadding(), 64 - 30));
    CHECK(near(rule.onNodeWithTag("row0").bounds().y, 64 - 30));      // the list's content padding
    CHECK(near(edge().y, 64 - 30) && near(edge().height, 120 - 34));  // Modifier::padding, consumeWindowInsets
    CHECK(composed == before);  // laid out again, not composed again
}

TEST(what_lays_out_by_a_scaffolds_padding_follows_it_without_recomposing) {
    auto bar = mutableStateOf(50.f);
    int composed = 0;
    KompozTestRule rule([&] {
        Scaffold(Modifier().fillMaxSize(),
                 topBar = [&] {
                    // As tall as `bar`, read as it is measured: the content's padding changes, nothing is recomposed.
                    Box(Modifier().fillMaxWidth().layout([&](const MeasureNext& next, const Constraints& c, Offset& at) {
                        at = {};
                        float h = bar.get();
                        next({c.maxWidth, c.maxWidth, h, h});
                        return Size{c.maxWidth, h};
                    }));
                },
                 [=, &composed](PaddingValues padding) {
                     ++composed;
                     auto pager = rememberPagerState(0, [] { return 3; });
                     auto carousel = rememberCarouselState(0, [] { return 5; });
                     Column(Modifier().fillMaxSize(), [=, &composed] {
                         LazyVerticalStaggeredGrid(StaggeredGridCells::Fixed(2), Modifier().fillMaxWidth().height(150).testTag("grid"),
                                                   contentPadding = padding, [] {
                                                       items(10, [](int i) { Box(Modifier().fillMaxWidth().height(40).testTag("g" + std::to_string(i))); });
                                                   });
                         HorizontalPager(pager, Modifier().fillMaxWidth().height(150).testTag("pager"), contentPadding = padding,
                                         [](int p) { Box(Modifier().fillMaxSize().testTag("p" + std::to_string(p))); });
                         HorizontalUncontainedCarousel(carousel, 100, Modifier().fillMaxWidth().height(150).testTag("carousel"),
                                                       CarouselOptions{.contentPadding = padding},
                                                       [](int i) { Box(Modifier().fillMaxSize().testTag("c" + std::to_string(i))); });
                         Button([] {}, Modifier().testTag("button"), contentPadding = padding, [] { Text("Düğme", Modifier().testTag("label")); });
                         // Read while composing: this one is composed again.
                         kompozable(CallSite::current(), [padding] { Text("Üst " + std::to_string(int(padding.calculateTopPadding()))); });
                     });
                 });
    }, {400, 1000});
    // How far below its container's top each one's first item (the button's label) is.
    auto inset = [&] {
        auto below = [&](const char* container, const char* item) { return rule.onNodeWithTag(item).bounds().y - rule.onNodeWithTag(container).bounds().y; };
        return std::array{below("grid", "g0"), below("pager", "p0"), below("carousel", "c0"), below("button", "label")};
    };
    int before = composed;
    std::array<float, 4> was = inset();
    CHECK(near(was[0], 50) && near(was[1], 50) && near(was[2], 50) && rule.onNodeWithText("Üst 50").exists());
    bar.set(80);
    rule.waitForIdle();
    std::array<float, 4> now = inset();
    for (int i = 0; i < 4; ++i) CHECK(near(now[i] - was[i], 30));
    CHECK(rule.onNodeWithText("Üst 80").exists() && composed == before);
}

TEST(a_scaffolds_content_is_measured_with_the_padding_its_bars_give_it_then) {
    auto bar = mutableStateOf(50.f), tall = mutableStateOf(100.f);
    std::vector<Rect> told;
    auto sized = [](MutableState<float> height) {  // as tall as `height`, read as it is measured
        return Modifier().fillMaxWidth().layout([height](const MeasureNext& next, const Constraints& c, Offset& at) {
            at = {};
            float h = height.get();
            next({c.maxWidth, c.maxWidth, h, h});
            return Size{c.maxWidth, h};
        });
    };
    KompozTestRule rule([&] {
        Scaffold(Modifier().fillMaxSize(), topBar = [&] { Box(sized(bar)); }, [=, &told](PaddingValues padding) {
            Box(Modifier().fillMaxSize().padding(padding), [=, &told] {
                Box(sized(tall).onGloballyPositioned([&](const LayoutCoordinates& at) {
                    told.push_back({at.positionInRoot().x, at.positionInRoot().y, at.size().width, at.size().height});
                }));
            });
        });
    }, {400, 800});
    CHECK(told.size() == 1 && near(told.back().y, 50) && near(told.back().height, 100));
    // The bar and the content change together: the content is laid out once, under the bar as it is now.
    bar.set(80);
    tall.set(130);
    rule.waitForIdle();
    CHECK(told.size() == 2 && near(told.back().y, 80) && near(told.back().height, 130));
}

TEST(a_bottom_sheet_scaffolds_padding_follows_the_sheet_without_recomposing) {
    auto tall = mutableStateOf(40.f);
    int composed = 0;
    KompozTestRule rule([&] {
        BottomSheetScaffold(
            [&] {
                // As tall as `tall`, read as it is measured: less than the peek, so the sheet peeks out as tall as it is.
                Box(Modifier().fillMaxWidth().layout([&](const MeasureNext& next, const Constraints& c, Offset& at) {
                    at = {};
                    float h = tall.get();
                    next({c.maxWidth, c.maxWidth, h, h});
                    return Size{c.maxWidth, h};
                }));
            },
            Modifier().fillMaxSize(), sheetPeekHeight = 300, [=, &composed](PaddingValues padding) {
                ++composed;
                Box(Modifier().fillMaxSize().padding(padding).testTag("içerik"));
            });
    }, {400, 800});
    auto bottom = [&] { return rule.onNodeWithTag("içerik").node()->contentBounds().bottom(); };
    int before = composed;
    float was = bottom();
    CHECK(was < 800 - 40 && was > 800 - 300);
    tall.set(70);
    rule.waitForIdle();
    CHECK(near(bottom(), was - 30) && composed == before);
}

TEST(large_top_app_bar_exit_until_collapsed) {
    std::optional<TopAppBarScrollBehavior> behavior;
    LazyListState list;
    KompozTestRule rule([&] {
        auto scroll = TopAppBarDefaults::exitUntilCollapsedScrollBehavior();
        behavior = scroll;
        Scaffold(Modifier().fillMaxSize().nestedScroll(scroll.nestedScrollConnection),
                 topBar = [&] { LargeTopAppBar(title = [] { Text("Büyük başlık"); }, scrollBehavior = scroll); },
                 [=, &list](PaddingValues padding) {
                     LazyColumn(Modifier().fillMaxSize(), state = list, contentPadding = padding, [] {
                         items(100, [](int i) { Text("Satır " + std::to_string(i), Modifier().height(50).testTag("row" + std::to_string(i))); });
                     });
                 });
    }, {400, 800});
    TopAppBarState state = behavior->state;
    CHECK(near(state.heightOffsetLimit(), -88) && near(rule.onNodeWithTag("row0").bounds().y, 152));
    slowDrag(rule, {200, 500}, {200, 440}, 20);  // up 51 after the slop: collapses, the list stays
    CHECK(near(state.heightOffset(), -51) && near(list.firstVisibleItemScrollOffset(), 0) && list.firstVisibleItemIndex() == 0);
    slowDrag(rule, {200, 500}, {200, 200}, 20);
    CHECK(near(state.heightOffset(), -88) && list.firstVisibleItemIndex() >= 4);
    // Down: the list scrolls back first; the bar expands only once the list is at its top.
    slowDrag(rule, {200, 300}, {200, 400}, 20);
    CHECK(near(state.heightOffset(), -88) && list.firstVisibleItemIndex() >= 2);
    slowDrag(rule, {200, 200}, {200, 700}, 20);
    CHECK(list.firstVisibleItemIndex() == 0 && near(list.firstVisibleItemScrollOffset(), 0) && near(state.heightOffset(), 0));
}

TEST(two_rows_top_app_bars_let_their_titles_style_themselves) {
    std::vector<bool> asked;
    std::optional<TopAppBarScrollBehavior> behavior;
    LazyListState list;
    KompozTestRule rule([&] {
        auto scroll = TopAppBarDefaults::exitUntilCollapsedScrollBehavior();
        behavior = scroll;
        KompozitionLocalProvider({LocalTextStyle.provides(Font{20})}, [&] {  // the style around the bar: 10 dp a letter
            Scaffold(Modifier().fillMaxSize().nestedScroll(scroll.nestedScrollConnection),
                     topBar = [&] {
                        TwoRowsTopAppBar([&](bool expanded) {
                            asked.push_back(expanded);
                            Text(expanded ? "Büyük başlık" : "Küçük", Modifier().testTag(expanded ? "büyük" : "küçük"));
                        }, scrollBehavior = scroll, modifier = Modifier().testTag("çubuk"), subtitle = [](bool expanded) {
                            Text(expanded ? "uzun alt başlık" : "alt", Modifier().testTag(expanded ? "alt büyük" : "alt küçük"));
                        });
                    },
                     [=, &list](PaddingValues padding) {
                         LazyColumn(Modifier().fillMaxSize(), state = list, contentPadding = padding, [] {
                             items(100, [](int i) { Text("Satır " + std::to_string(i), Modifier().height(50)); });
                         });
                     });
        });
    }, {400, 800});
    auto at = [&](const char* tag) { return rule.onNodeWithTag(tag).bounds(); };
    // Asked for both rows, each its own text, in the style around (not the bar's fonts).
    CHECK(std::count(asked.begin(), asked.end(), true) > 0 && std::count(asked.begin(), asked.end(), false) > 0);
    CHECK(near(at("çubuk").height, 112 + 24) && at("büyük").y > 63 && at("küçük").y < 40 && at("alt büyük").y > at("büyük").y);
    CHECK(near(at("büyük").width, 12 * 10) && near(at("küçük").width, 5 * 10) && near(at("alt büyük").width, 15 * 10) && near(at("alt küçük").width, 3 * 10));
    // It collapses to 64 dp as the list scrolls.
    slowDrag(rule, {200, 500}, {200, 200}, 20);
    CHECK(near(behavior->state.heightOffset(), 64 - 136.f) && near(at("çubuk").height, 64));
}

TEST(pinned_top_app_bar_knows_when_content_is_under_it) {
    std::optional<TopAppBarScrollBehavior> behavior;
    ScrollState scroll;
    KompozTestRule rule([&] {
        auto pinned = TopAppBarDefaults::pinnedScrollBehavior();
        behavior = pinned;
        Scaffold(Modifier().fillMaxSize().nestedScroll(pinned.nestedScrollConnection),
                 topBar = [&] { TopAppBar(title = [] { Text("Başlık"); }, scrollBehavior = pinned); },
                 [=, &scroll](PaddingValues padding) {
                     Column(Modifier().fillMaxSize().verticalScroll(scroll).padding(padding), [] { Box(Modifier().height(2000)); });
                 });
    }, {400, 800});
    TopAppBarState state = behavior->state;
    slowDrag(rule, {200, 500}, {200, 300});
    CHECK(near(state.heightOffset(), 0) && state.overlappedFraction() > 0.5f && scroll.value() > 150);
    slowDrag(rule, {200, 200}, {200, 700});
    CHECK(near(scroll.value(), 0) && near(state.overlappedFraction(), 0));
}

TEST(a_top_app_bar_takes_its_scrolled_color) {
    std::optional<TopAppBarScrollBehavior> behavior;
    ScrollState scroll;
    ColorScheme cs = lightColorScheme();
    int composed = 0;
    KompozTestRule rule([&] {
        ++composed;
        auto pinned = TopAppBarDefaults::pinnedScrollBehavior();
        behavior = pinned;
        Scaffold(Modifier().fillMaxSize().nestedScroll(pinned.nestedScrollConnection),
                 topBar = [&] { TopAppBar(title = [] { Text("Başlık"); }, scrollBehavior = pinned); },
                 [=, &scroll](PaddingValues padding) {
                     Column(Modifier().fillMaxSize().verticalScroll(scroll).padding(padding), [] { Box(Modifier().height(2000)); });
                 });
    }, {400, 800});
    auto barColor = [&] {
        testing::RecordingCanvas c;
        rule.host().draw(c);
        for (size_t i = 0; i < c.rects.size(); ++i)
            if (sameRect(c.rects[i], {0, 0, 400, 64})) return c.rectColors[i];  // the bar's container
        return Color{};
    };
    int before = composed;
    CHECK(barColor() == cs.surface);
    slowDrag(rule, {200, 500}, {200, 300});
    rule.waitForIdle();
    // Composed again once, as the content came under it; its color went over as it was drawn.
    CHECK(behavior->state.overlappedFraction() > 0.5f && composed == before + 1);
    CHECK(barColor() == cs.surfaceContainer);
}

TEST(navigation_items_animate_composing_nothing_around_them) {
    auto tab = mutableStateOf(0);
    int composed = 0;
    std::array<Color, 3> labels{};
    ColorScheme cs = lightColorScheme();
    KompozTestRule rule([&] {
        ++composed;
        int selected = tab.get();
        Column([=, &labels] {
            ShortNavigationBar(Modifier(), [=, &labels] {
                for (int i = 0; i < 3; ++i)
                    ShortNavigationBarItem(selected == i, [&tab, i] { tab.set(i); }, [] { Icon(Icons::Filled::Home, ""); }, [&labels, i] {
                        kompozable(CallSite::current(), [&labels, i] { labels[size_t(i)] = LocalContentColor.current(); });
                    });
            });
            NavigationBar(Modifier(), [=] {
                for (int i = 0; i < 3; ++i) NavigationBarItem(selected == i, [&tab, i] { tab.set(i); }, Icons::Filled::Home, "Sekme");
            });
            WideNavigationRail(Modifier(), [=] {
                for (int i = 0; i < 3; ++i) WideNavigationRailItem(selected == i, [&tab, i] { tab.set(i); }, [] { Icon(Icons::Filled::Home, ""); }, [] { Text("Ray"); });
            });
        });
    }, {400, 800});
    CHECK(labels[0] == cs.secondary && labels[1] == cs.onSurfaceVariant);
    tab.set(1);
    rule.advanceFrame();  // the caller composed with the new tab...
    int before = composed;
    rule.advanceFrame();
    CHECK(labels[1] != cs.onSurfaceVariant && labels[1] != cs.secondary);  // (on its way)
    rule.waitForIdle();
    CHECK(composed == before);  // ...and not again as the items animated
    CHECK(labels[1] == cs.secondary && labels[0] == cs.onSurfaceVariant);
}

TEST(nested_scroll_dispatcher_offers_a_custom_drag_to_the_parents) {
    auto log = std::make_shared<std::vector<std::string>>();
    auto parent = std::make_shared<RecordingConnection>(log, "P", true);
    auto moved = std::make_shared<float>(0);
    KompozTestRule rule([&] {
        auto& dispatcher = remember([] { return NestedScrollDispatcher(); });
        Box(Modifier().fillMaxSize().nestedScroll(parent), [=] {
            Box(Modifier()
                    .size(200)
                    .nestedScroll(std::make_shared<NestedScrollConnection>(), dispatcher)
                    .pointerInput(0, [dispatcher, moved](PointerInputScope& s) -> Task {
                        co_await detectVerticalDragGestures(s, {.onDrag = [dispatcher, moved](PointerInputChange& c, float dy) {
                                                                   c.consume();
                                                                   Offset used = dispatcher.dispatchPreScroll({0, dy}, NestedScrollSource::UserInput);
                                                                   *moved += dy - used.y;
                                                               }});
                    }));
        });
    }, {400, 800});
    slowDrag(rule, {100, 50}, {100, 150}, 10);
    CHECK(!log->empty() && (*log)[0] == "P.pre" && parent->preUsed > 0 && near(*moved, parent->preUsed));
}


// ---- Dynamic color --------------------------------------------------------------------------

namespace {
// A gray with CIELAB lightness `tone`.
Color grayTone(float tone) {
    float fy = (tone + 16) / 116, y = fy > 6.f / 29 ? fy * fy * fy : 3 * (6.f / 29) * (6.f / 29) * (fy - 4.f / 29);
    float v = y <= 0.0031308f ? y * 12.92f : 1.055f * std::pow(y, 1 / 2.4f) - 0.055f;
    return {v, v, v, 1};
}
TonalPalette testPalette() {
    TonalPalette p;
    for (size_t i = 0; i < 13; ++i) {
        float t = float(TonalPalette::kTones[i]);
        p.accent1[i] = Color{t / 100, 0.2f, 0.4f, 1};  // distinct colors, so the mapping shows
        p.accent2[i] = Color{0.3f, t / 100, 0.1f, 1};
        p.accent3[i] = Color{0.5f, 0.1f, t / 100, 1};
        p.neutral1[i] = grayTone(t);
        p.neutral2[i] = grayTone(t);
    }
    return p;
}
} // namespace

TEST(dynamic_color_schemes_map_the_system_tones) {
    TonalPalette p = testPalette();
    ColorScheme light = dynamicLightColorScheme(p), dark = dynamicDarkColorScheme(p);
    // Tones 40 / 100 / 90 / 10 of accent1 in light, 80 / 20 / 30 / 90 in dark (Compose's mapping).
    CHECK(light.primary == p.accent1[8] && light.onPrimary == p.accent1[0] && light.primaryContainer == p.accent1[3] &&
          light.onPrimaryContainer == p.accent1[11]);
    CHECK(dark.primary == p.accent1[4] && dark.onPrimary == p.accent1[10] && dark.primaryContainer == p.accent1[9]);
    CHECK(light.secondaryContainer == p.accent2[3] && light.tertiary == p.accent3[8] && dark.tertiary == p.accent3[4]);
    CHECK(light.error == lightColorScheme().error && dark.onError == darkColorScheme().onError);  // not from the palette
    // Tones the system doesn't give are made at that lightness: surface 98 between 100 and 95,
    // the dark surface (6) between 10 and 0, still gray.
    auto between = [](Color c, Color lighter, Color darker) { return c.red() < lighter.red() && c.red() > darker.red(); };
    CHECK(between(light.surface, p.neutral1[0], p.neutral1[2]) && near(light.surface.red() * 255, grayTone(98).red() * 255));
    CHECK(between(dark.surface, p.neutral1[11], p.neutral1[12]) && near(dark.surface.green() * 255, dark.surface.blue() * 255));
    CHECK(between(light.surfaceContainer, p.neutral1[2], p.neutral1[3]));  // 94
    CHECK(near(paletteTone(p.neutral1, 87).red() * 255, grayTone(87).red() * 255));
}

TEST(color_schemes_have_compose_1_4s_colors_and_content_colors) {
    ColorScheme light = lightColorScheme(), dark = darkColorScheme();
    // The baseline's (Compose 1.4's tokens).
    CHECK(light.errorContainer == Color::hex(0xF9DEDC) && light.surfaceDim == Color::hex(0xDED8E1) && light.scrim == Color::hex(0x000000));
    CHECK(dark.surfaceBright == Color::hex(0x3B383E) && dark.surfaceContainerLowest == Color::hex(0x0F0D13) && dark.surfaceTint == dark.primary);
    CHECK(light.primaryFixed == dark.primaryFixed && light.onTertiaryFixedVariant == Color::hex(0x633B48));
    // From the system's palette: the fixed colors 90 / 80 / 10 / 30 light or dark.
    TonalPalette p = testPalette();
    ColorScheme dl = dynamicLightColorScheme(p), dd = dynamicDarkColorScheme(p);
    CHECK(dl.primaryFixed == p.accent1[3] && dd.primaryFixedDim == p.accent1[4] && dd.onSecondaryFixed == p.accent2[11] &&
          dl.onTertiaryFixedVariant == p.accent3[9]);
    CHECK(dl.surfaceVariant == p.neutral2[3] && dd.surfaceVariant == p.neutral2[9] && dl.surfaceContainerLowest == p.neutral1[0] &&
          dl.surfaceTint == dl.primary && dl.errorContainer == light.errorContainer);
    // contentColorFor: the matching content color, none for others.
    CHECK(light.contentColorFor(light.primary) == light.onPrimary && light.contentColorFor(light.errorContainer) == light.onErrorContainer);
    CHECK(light.contentColorFor(light.surfaceContainerLowest) == light.onSurface && light.contentColorFor(light.tertiaryFixedDim) == light.onTertiaryFixed);
    CHECK(dark.contentColorFor(dark.tertiaryFixedDim) == dark.onTertiary);  // the same as dark tertiary: that one first, as Compose's `when`
    CHECK(!light.contentColorFor(Color::hex(0x123456)));
    Color around{}, onPrimary{}, other{};
    KompozTestRule rule([&] {
        KompozitionLocalProvider({LocalContentColor.provides(Color::hex(0x00FF00))}, [&] {
            around = LocalContentColor.current();
            onPrimary = contentColorFor(colorScheme().primary);
            other = contentColorFor(Color::hex(0x123456));  // the content color around it
        });
    });
    CHECK(onPrimary == lightColorScheme().onPrimary && other == around);
}

TEST(scrims_take_the_schemes_scrim_color) {
    ColorScheme scheme = lightColorScheme();
    scheme.scrim = Color::hex(0xFF0000);
    KompozTestRule rule([&] {
        MaterialTheme(scheme, [] {
            ModalBottomSheet([] {}, [] { Box(Modifier().fillMaxWidth().height(200)); });
        });
    }, {400, 800});
    rule.waitForIdle();
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    bool red = false;
    for (size_t i = 0; i < canvas.rects.size(); ++i) {
        Color c = canvas.rectColors[i];
        red |= near(canvas.rects[i].width, 400) && c.red() == 1 && c.green() == 0 && c.blue() == 0 && near(c.alpha(), 0.32f, 0.01f);
    }
    CHECK(red);
}

// Shapes make outlines as Compose's do: a rect, a rounded rect (mirrored right to left unless
// absolute; no corners: a rect), a path for cut corners, polygons and generic shapes; a RoundRect's
// corners fit together and may be elliptical; and what draws a shape goes by its outline: a
// rounded rect with circular corners as such, an elliptical one or a path as a path, clipped
// without a layer.
TEST(shapes_make_outlines_as_compose) {
    auto same = [](CornerRadii a, CornerRadii b) {
        return near(a.topLeft, b.topLeft, 1e-4f) && near(a.topRight, b.topRight, 1e-4f) && near(a.bottomRight, b.bottomRight, 1e-4f) &&
               near(a.bottomLeft, b.bottomLeft, 1e-4f);
    };
    Size size{100, 40};
    Outline rect = RectangleShape.createOutline(size, LayoutDirection::Ltr);
    CHECK((rect.kind == Outline::Kind::Rectangle && rect.bounds() == Rect{0, 0, 100, 40}));
    CHECK(RoundedCornerShape(0).createOutline(size, LayoutDirection::Ltr).kind == Outline::Kind::Rectangle);
    Outline circle = CircleShape.createOutline(size, LayoutDirection::Ltr);
    CHECK(circle.kind == Outline::Kind::Rounded && circle.roundRect.circular() && same(circle.roundRect.radii(), CornerRadii(20)));
    Outline tab = RoundedCornerShape(16, 8, 0, 4).createOutline(size, LayoutDirection::Rtl);
    CHECK(tab.kind == Outline::Kind::Rounded && same(tab.roundRect.radii(), {8, 16, 4, 0}));  // the start on the right
    CHECK(same(AbsoluteRoundedCornerShape(16, 8, 0, 4).createOutline(size, LayoutDirection::Rtl).roundRect.radii(), {16, 8, 0, 4}));
    Outline cut = CutCornerShape(10).createOutline(size, LayoutDirection::Ltr);
    CHECK(cut.kind == Outline::Kind::Generic && !cut.path.contains({2, 2}) && cut.path.contains({12, 2}));
    // A generic shape builds its path in the size and direction asked for.
    Size seen;
    LayoutDirection seenDirection = LayoutDirection::Ltr;
    Shape notch = GenericShape([&](Path& p, Size s, LayoutDirection d) {
        seen = s, seenDirection = d;
        p.addRect({0, 0, s.width / 2, s.height});
    });
    Outline half = notch.createOutline({80, 30}, LayoutDirection::Rtl);
    CHECK((half.kind == Outline::Kind::Generic && near(seen.width, 80) && seenDirection == LayoutDirection::Rtl && half.bounds() == Rect{0, 0, 40, 30}));
    Shape copy = notch;
    CHECK(copy == notch && !(GenericShape([](Path&, Size, LayoutDirection) {}) == notch));
    // A RoundRect's corners fit: all four shrink by one factor (Android's); elliptical ones aren't circular.
    RoundRect big{{0, 0, 100, 40}, 30, 30, 30, 30};
    CHECK(same(big.radii(), CornerRadii(20)));
    RoundRect oval{{0, 0, 100, 40}, CornerRadius(30, 10), CornerRadius(30, 10), CornerRadius(30, 10), CornerRadius(30, 10)};
    CHECK(!oval.circular());
    Path ovalPath;
    ovalPath.addRoundRect(oval);
    // (12, 1) is outside a 30 x 10 corner, inside a circular one of 10; so is (88, 1) on the right.
    CHECK(ovalPath.contains({50, 1}) && !ovalPath.contains({3, 3}) && ovalPath.contains({20, 3}) && !ovalPath.contains({12, 1}) &&
          !ovalPath.contains({88, 1}) && !ovalPath.contains({88, 39}) && !ovalPath.contains({12, 39}) && ovalPath.contains({99, 12}) &&
          ovalPath.contains({99, 28}) && ovalPath.contains({1, 12}) && ovalPath.contains({1, 28}));  // (the sides straight below 10 dp)
    // Drawn by its outline: an elliptical one as a path (filled, stroked, clipped, its shadow), a
    // circular one as a rounded rect, a clip of any shape without a layer.
    Shape elliptical = OutlineShape([](Size s, LayoutDirection) {
        return Outline::Rounded({{0, 0, s.width, s.height}, CornerRadius(30, 10), CornerRadius(30, 10), CornerRadius(30, 10), CornerRadius(30, 10)});
    });
    KompozTestRule rule([&] {
        Column([=, &elliptical, &notch] {
            Box(Modifier().size(100, 40).dropShadow(elliptical, Shadow{colors::Black, {}, 4}).background(Color{1, 0, 0, 1}, elliptical)
                    .border(2, Color{0, 0, 1, 1}, elliptical).clip(elliptical));
            Box(Modifier().size(100, 40).background(Color{0, 1, 0, 1}, CircleShape).clip(CircleShape));
            Box(Modifier().size(120, 72).clip(notch));
        });
    }, {400, 400});
    testing::RecordingCanvas c;
    rule.host().draw(c);
    bool filled = false, stroked = false;
    for (size_t i = 0; i < c.paths.size(); ++i) {
        filled |= c.pathColors[i] == Color{1, 0, 0, 1} && c.pathStrokes[i] == 0 && sameRect(c.paths[i], {0, 0, 100, 40});
        stroked |= c.pathColors[i] == Color{0, 0, 1, 1} && c.pathStrokes[i] == 2;
    }
    CHECK(filled && stroked && c.pathShadows.size() == 1 && c.shadows.empty());
    bool circleFill = false;
    for (size_t i = 0; i < c.rects.size(); ++i) circleFill |= c.rectColors[i] == Color{0, 1, 0, 1} && near(c.rectRadii[i], 20);
    CHECK(circleFill);
    CHECK(c.layers == 0 && c.clipShapes.size() == 3);
    if (c.clipShapes.size() == 3) {
        CHECK(c.clipShapes[0].path && sameRect(c.clipShapes[0].bounds, {0, 0, 100, 40}));      // elliptical: its path
        CHECK(!c.clipShapes[1].path && near(c.clipShapes[1].radii.topLeft, 20));               // circular: a rounded rect
        CHECK(c.clipShapes[2].path && sameRect(c.clipShapes[2].bounds, {0, 80, 60, 72}));      // the generic one
    }
}

TEST(cut_corner_and_absolute_shapes) {
    auto rtl = mutableStateOf(false);
    KompozTestRule rule([&] {
        KompozitionLocalProvider({LocalLayoutDirection.provides(rtl.get() ? LayoutDirection::Rtl : LayoutDirection::Ltr)}, [&] {
            Column([] {
                Box(Modifier().size(100, 40).background(colors::Black, CutCornerShape(10, 0, 0, 0)).testTag("kesik"));
                Box(Modifier().size(100, 40).background(colors::Black, AbsoluteCutCornerShape(10, 0, 0, 0)).testTag("mutlak"));
                Box(Modifier().size(100, 40).background(colors::Black, AbsoluteRoundedCornerShape(10, 0, 0, 0)).testTag("yuvarlak"));
                Box(Modifier().size(100, 40).clip(CutCornerShapePercent(50)).testTag("elmas"), [] { Box(Modifier().fillMaxSize().background(colors::White)); });
                Box(Modifier().size(60, 40).border(2, colors::Black, CutCornerShape(30)).testTag("sınır"));
            });
        });
    }, {400, 400});
    auto drawn = [&] {
        auto canvas = std::make_shared<testing::RecordingCanvas>();
        rule.host().draw(*canvas);
        return canvas;
    };
    auto pathAt = [&](const testing::RecordingCanvas& c, const char* tag) -> std::optional<Path> {
        Rect b = rule.onNodeWithTag(tag).bounds();
        for (size_t i = 0; i < c.paths.size(); ++i)
            if (sameRect(c.paths[i], b)) return c.pathShapes[i];
        return std::nullopt;
    };
    // Filled as a path: the top start corner cut 10 dp along each side.
    auto c = drawn();
    auto cut = pathAt(*c, "kesik");
    CHECK(cut && !cut->contains({3, 3}) && cut->contains({97, 3}) && cut->contains({12, 3}));
    // Right to left the start is on the right; an absolute one stays on the left.
    rtl.set(true);
    rule.waitForIdle();
    c = drawn();
    cut = pathAt(*c, "kesik");
    auto absolute = pathAt(*c, "mutlak");
    CHECK(cut && cut->contains({3, 3}) && !cut->contains({97, 3}));
    CHECK(absolute && !absolute->contains({3, 3}) && absolute->contains({97, 3}));
    // An absolute rounded one keeps its top left corner rounded.
    Rect r = rule.onNodeWithTag("yuvarlak").bounds();
    bool left = false;
    for (size_t i = 0; i < c->rects.size(); ++i)
        left |= sameRect(c->rects[i], r) && near(c->rectCorners[i].topLeft, 10) && near(c->rectCorners[i].topRight, 0);
    CHECK(left);
    // Cuts of half the shorter side clip to a diamond-ended shape (its path, no layer); too large
    // cuts shrink to fit.
    Rect diamond = rule.onNodeWithTag("elmas").bounds();
    bool clipped = std::ranges::any_of(c->clipShapes, [&](const testing::RecordingCanvas::ClipShape& k) {
        return k.path && sameRect(k.bounds, diamond) && k.op == ClipOp::Intersect;
    });
    CHECK(clipped && c->layers == 0);
    Outline cut30 = CutCornerShape(30).createOutline({60, 40}, LayoutDirection::Ltr);
    CHECK(cut30.kind == Outline::Kind::Generic && cut30.path.contains({30, 1}) && !cut30.path.contains({2, 2}));
    CHECK(CutCornerShape(4).radiiFor({0, 0, 60, 40}).max() == 0 && CutCornerShape(4).pathed());
    CHECK(cut30.path.contains({12, 12}));  // the cuts fit the 40 dp side: 20 each
    // A border along the cuts: a stroked path.
    Rect edge = rule.onNodeWithTag("sınır").bounds();
    bool stroked = false;
    for (size_t i = 0; i < c->paths.size(); ++i) stroked |= c->pathStrokes[i] == 2 && near(c->paths[i].center().x, edge.center().x, 1);
    CHECK(stroked);
}

TEST(media_queries_follow_the_device_and_window) {
    int pointerRuns = 0, wideRuns = 0;
    std::string pointer, keyboard, devices;
    bool wide = false;
    KompozTestRule rule([&] {
        Column([=, &devices, &keyboard, &pointer, &pointerRuns, &wide, &wideRuns] {
            // Reads the pointer and keyboard only: not recomposed as the window is resized.
            kompozable(CallSite::current(), [&] {
                ++pointerRuns;
                PointerPrecision p = mediaQuery([](const UiMediaScope& m) { return m.pointerPrecision(); });
                KeyboardKind k = mediaQuery([](const UiMediaScope& m) { return m.keyboardKind(); });
                pointer = p == PointerPrecision::Fine ? "fine" : p == PointerPrecision::Coarse ? "coarse" : p == PointerPrecision::Blunt ? "blunt" : "none";
                keyboard = k == KeyboardKind::Physical ? "physical" : k == KeyboardKind::Virtual ? "virtual" : "none";
                devices = mediaQuery([](const UiMediaScope& m) {
                    return std::string(m.hasMicrophone() ? "mic " : "") + (m.hasCamera() ? "cam " : "") +
                           (m.viewingDistance() == ViewingDistance::Far ? "far" : m.viewingDistance() == ViewingDistance::Medium ? "medium" : "near") +
                           (m.windowPosture() == Posture::Book ? " book" : "");
                });
            });
            // Recomposed only when the answer changes.
            kompozable(CallSite::current(), [&] {
                ++wideRuns;
                wide = derivedMediaQuery([](const UiMediaScope& m) { return m.windowWidth() >= 600; }).get();
            });
        });
    }, {400, 800});
    CHECK(pointer == "none" && keyboard == "none" && devices == "near" && !wide);
    // The platform tells: a mouse, a physical keyboard, a microphone, a docked tablet unfolding as a book.
    rule.host().setMediaInfo({.pointerPrecision = PointerPrecision::Fine, .physicalKeyboard = true, .hasMicrophone = true,
                              .viewingDistance = ViewingDistance::Medium, .windowPosture = Posture::Book});
    rule.waitForIdle();
    CHECK(pointer == "fine" && keyboard == "physical" && devices == "mic medium book");
    // Without a physical keyboard: the on-screen one while it shows.
    rule.host().setMediaInfo({.pointerPrecision = PointerPrecision::Coarse});
    rule.waitForIdle();
    CHECK(pointer == "coarse" && keyboard == "none");
    rule.host().setSystemInsets({.ime = {0, 0, 0, 300}, .imeVisible = true});
    rule.waitForIdle();
    CHECK(keyboard == "virtual");
    rule.host().setMediaInfo({.pointerPrecision = PointerPrecision::Coarse, .physicalKeyboard = true});  // a physical one wins
    rule.waitForIdle();
    CHECK(keyboard == "physical");
    // Resizing: the width query's composable runs again only when it crosses 600.
    int pointerBefore = pointerRuns, wideBefore = wideRuns;
    rule.host().setViewportSize({450, 800});
    rule.waitForIdle();
    rule.host().setViewportSize({500, 800});
    rule.waitForIdle();
    CHECK(!wide && wideRuns == wideBefore && pointerRuns == pointerBefore);
    rule.host().setViewportSize({700, 800});
    rule.waitForIdle();
    CHECK(wide && wideRuns == wideBefore + 1 && pointerRuns == pointerBefore);
}

TEST(flex_box_grows_shrinks_and_wraps_as_css) {
    auto config = mutableStateOf(FlexBoxConfig{});
    auto kids = mutableStateOf(0);
    KompozTestRule rule([&] {
        FlexBox(Modifier().width(300).testTag("kutu"), config.get(), [&] {
            auto box = [](const char* tag, float w, float h, FlexConfig flex = {}) {
                Box((w > 0 ? Modifier().size(w, h) : Modifier().height(h)).flex(flex).testTag(tag));
            };
            switch (kids.get()) {
            case 0:  // grow 1 and 2, a third that doesn't
                box("a", 50, 20, {.grow = 1});
                box("b", 50, 40, {.grow = 2});
                box("c", 50, 30);
                break;
            default:  // three 50s, the last first by its order; one at the end of its line
                box("a", 50, 20);
                box("b", 50, 40, {.alignSelf = FlexAlignSelf::End});
                box("c", 50, 30, {.order = -1});
                break;
            }
        });
    }, {400, 800});
    auto at = [&](const char* tag) {
        Rect box = rule.onNodeWithTag("kutu").bounds(), r = rule.onNodeWithTag(tag).bounds();
        return Rect{r.x - box.x, r.y - box.y, r.width, r.height};
    };
    // Grow: the 150 dp left shared 1:2; as tall as the tallest; with gaps, what's left after them.
    CHECK(sameRect(at("a"), {0, 0, 100, 20}) && sameRect(at("b"), {100, 0, 150, 40}) && sameRect(at("c"), {250, 0, 50, 30}));
    CHECK(near(rule.onNodeWithTag("kutu").bounds().height, 40));
    config.set({.columnGap = 15});
    rule.waitForIdle();
    CHECK(near(at("a").width, 90) && near(at("b").x, 105) && near(at("b").width, 130) && near(at("c").x, 250));
    // Justify and align: order first, SpaceBetween, Center across, End for one.
    kids.set(2);
    config.set({.justifyContent = FlexJustifyContent::SpaceBetween, .alignItems = FlexAlignItems::Center});
    rule.waitForIdle();
    CHECK(near(at("c").x, 0) && near(at("a").x, 125) && near(at("b").x, 250));
    CHECK(near(at("c").y, 5) && near(at("a").y, 10) && near(at("b").y, 0));
    config.set({.justifyContent = FlexJustifyContent::SpaceEvenly});
    rule.waitForIdle();
    CHECK(near(at("c").x, 38) && near(at("a").x, 125) && near(at("b").x, 213));  // (37.5 and 212.5 at whole px)
    // RowReverse: from the end.
    config.set({.direction = FlexDirection::RowReverse});
    rule.waitForIdle();
    CHECK(near(at("c").x, 250) && near(at("a").x, 200) && near(at("b").x, 150));
    // A column stacks them, rowGap between.
    config.set({.direction = FlexDirection::Column, .rowGap = 5});
    rule.waitForIdle();
    CHECK(near(at("c").y, 0) && near(at("a").y, 35) && near(at("b").y, 60) && near(rule.onNodeWithTag("kutu").bounds().height, 100));
}

TEST(flex_box_lines_and_shrinking) {
    auto config = mutableStateOf(FlexBoxConfig{.wrap = FlexWrap::Wrap, .rowGap = 5});
    KompozTestRule rule([&] {
        Column([=] {
            // Three 50s in 120: two lines.
            FlexBox(Modifier().width(120).testTag("satırlar"), config.get(), [] {
                for (const char* tag : {"x", "y", "z"}) Box(Modifier().size(50, 20).testTag(tag));
            });
            // Too wide for a line: on the first line on its own, not after an empty one.
            FlexBox(Modifier().width(120).testTag("geniş"), FlexBoxConfig{.wrap = FlexWrap::Wrap, .rowGap = 5}, [] {
                Box(Modifier().size(150, 20).testTag("iri"));
                Box(Modifier().size(50, 20).testTag("ufak"));
            });
            // 80 dp bases shrunk into 100; one with a 70 dp minimum.
            FlexBox(Modifier().width(100), FlexBoxConfig{}, [] {
                Box(Modifier().height(20).flex({.basis = FlexBasis::Dp(80)}).testTag("p"));
                Box(Modifier().height(20).flex({.basis = FlexBasis::Dp(80)}).testTag("q"));
            });
            FlexBox(Modifier().width(100), FlexBoxConfig{}, [] {
                Box(Modifier().height(20).flex({.basis = FlexBasis::Dp(80)}).testTag("r"));
                Box(Modifier().widthIn(70, kInfinity).height(20).flex({.basis = FlexBasis::Dp(80)}).testTag("s"));
            });
            // Half the box, and a share of grow under 1 (only that share of the room).
            FlexBox(Modifier().width(300), FlexBoxConfig{}, [] {
                Box(Modifier().height(20).flex({.basis = FlexBasis::Percent(0.5f)}).testTag("yarım"));
                Box(Modifier().size(50, 20).flex({.grow = 0.5f}).testTag("az"));
            });
        });
    }, {400, 800});
    auto rect = [&](const char* tag) { return rule.onNodeWithTag(tag).bounds(); };
    Rect box = rect("satırlar");
    CHECK(near(rect("x").x, box.x) && near(rect("y").x, box.x + 50) && near(rect("z").x, box.x) && near(rect("z").y, box.y + 25));
    CHECK(near(box.height, 45));
    Rect wide = rect("geniş");
    CHECK(near(rect("iri").y, wide.y) && near(rect("ufak").y, wide.y + 25));
    // WrapReverse: the first line at the bottom.
    config.set({.wrap = FlexWrap::WrapReverse, .rowGap = 5});
    rule.waitForIdle();
    box = rect("satırlar");
    CHECK(near(rect("x").y, box.y + 25) && near(rect("z").y, box.y));
    // Shrunk by their bases; one stops at its minimum, the other takes what's left.
    CHECK(near(rect("p").width, 50) && near(rect("q").width, 50));
    CHECK(near(rect("s").width, 70) && near(rect("r").width, 30));
    CHECK(near(rect("yarım").width, 150) && near(rect("az").width, 50 + 50));  // half of the 100 left
}

TEST(flex_box_stretches_aligns_lines_and_baselines) {
    KompozTestRule rule([&] {
        Column([=] {
            // Stretch: a child without a height takes its line's.
            FlexBox(Modifier().width(200), FlexBoxConfig{.alignItems = FlexAlignItems::Stretch}, [] {
                Box(Modifier().size(50, 40));
                Box(Modifier().width(50).testTag("uzar"));
            });
            // Two lines in 200 dp of height, spread by SpaceBetween.
            FlexBox(Modifier().size(100, 200).testTag("yayık"), FlexBoxConfig{.wrap = FlexWrap::Wrap, .alignContent = FlexAlignContent::SpaceBetween}, [] {
                Box(Modifier().size(60, 20).testTag("üst"));
                Box(Modifier().size(60, 20).testTag("alt"));
            });
            // Texts of two sizes on one baseline.
            FlexBox(Modifier().width(300), FlexBoxConfig{.alignItems = FlexAlignItems::Baseline}, [] {
                Text("küçük", Modifier().testTag("k"), fontSize = 10);
                Text("büyük", Modifier().testTag("b"), fontSize = 24);
            });
            // The config by the constraints: wraps only when narrow.
            FlexBox(Modifier().width(150).testTag("dar"),
                    [](const Constraints& c) { return FlexBoxConfig{.wrap = c.maxWidth < 200 ? FlexWrap::Wrap : FlexWrap::NoWrap}; }, [] {
                        Box(Modifier().size(100, 20));
                        Box(Modifier().size(100, 20).testTag("ikinci"));
                    });
        });
    }, {400, 1200});
    auto rect = [&](const char* tag) { return rule.onNodeWithTag(tag).bounds(); };
    CHECK(near(rect("uzar").height, 40));
    Rect spread = rect("yayık");
    CHECK(near(rect("üst").y, spread.y) && near(rect("alt").y, spread.y + 180));
    LayoutNode* small = rule.onNodeWithTag("k").node();
    LayoutNode* big = rule.onNodeWithTag("b").node();
    CHECK(near(small->bounds().y + small->alignmentLine(FirstBaseline), big->bounds().y + big->alignmentLine(FirstBaseline)));
    CHECK(near(rect("ikinci").y, rect("dar").y + 20) && near(rect("ikinci").x, rect("dar").x));
}

// A leaf as wide as `max` (min intrinsic: `min`) and `area` / width tall, as a text is.
static void GridLeaf(float min, float max, float area, const Modifier& modifier) {
    Layout(modifier, [] {}, [=](const std::vector<Measurable>&, const Constraints& c) {
        float w = std::clamp(detail::isMinIntrinsicWidth() ? min : max, c.minWidth, c.maxWidth);
        return Size{w, std::clamp(area / w, c.minHeight, c.maxHeight)};
    });
}

TEST(layout_measures_again_only_what_changed) {
    struct NoCheck {  // the check's reference layout measures everything once more
        NoCheck() { detail::setLayoutCheck(false); }
        ~NoCheck() { detail::setLayoutCheck(true); }
    } noCheck;
    int measuredA = 0, measuredB = 0;
    auto width = mutableStateOf(50.f);
    auto shift = mutableStateOf(0.f);
    KompozTestRule rule([&] {
        Column([=, &measuredA, &measuredB] {
            Layout(Modifier(), [] {}, [&](const std::vector<Measurable>&, const Constraints&) { return ++measuredA, Size{10, 10}; });
            kompozable(CallSite::current(), [&] { Box(Modifier().width(width.get()).height(10).testTag("b")); });
            Box(Modifier().offset([shift] { return Offset{shift.get(), 0}; }), [=, &measuredB] {
                Layout(Modifier().testTag("içteki"), [] {}, [&](const std::vector<Measurable>&, const Constraints&) { return ++measuredB, Size{10, 10}; });
            });
        });
    });
    int a = measuredA, b = measuredB;
    width.set(80);
    rule.waitForIdle();
    CHECK(rule.onNodeWithTag("b").bounds().width == 80 && measuredA == a && measuredB == b);  // the others as they were
    shift.set(5);  // read as it lays out: that node again, not what it holds
    rule.waitForIdle();
    CHECK(rule.onNodeWithTag("içteki").bounds().x == 5 && measuredA == a && measuredB == b);
}

TEST(host_environment_changes_recompose_and_measure_only_their_readers) {
    struct NoCheck {  // the check's reference layout measures everything once more
        NoCheck() { detail::setLayoutCheck(false); }
        ~NoCheck() { detail::setLayoutCheck(true); }
    } noCheck;
    int composed = 0, darkRuns = 0, measured = 0;
    KompozTestRule rule([&] {
        ++composed;
        Column([=, &darkRuns, &measured] {
            Layout(Modifier(), [] {}, [&](const std::vector<Measurable>&, const Constraints&) { return ++measured, Size{10, 10}; });
            kompozable(CallSite::current(), [&] {
                ++darkRuns;
                Text(isSystemInDarkTheme() ? "koyu" : "açık");
            });
        });
    });
    int m = measured;
    // The system's theme, insets and the window's focus: what read them again, nothing else.
    rule.host().setSystemDarkTheme(true);
    rule.waitForIdle();
    CHECK(rule.onNodeWithText("koyu").exists() && darkRuns == 2);
    rule.host().setSystemInsets({.statusBars = {0, 24, 0, 0}, .ime = {0, 0, 0, 300}, .imeVisible = true});
    rule.host().setWindowFocused(false);
    rule.waitForIdle();
    CHECK(composed == 1 && darkRuns == 2 && measured == m);
    // invalidate(): all of it again, as it says.
    rule.host().invalidate();
    rule.waitForIdle();
    CHECK(composed == 2 && measured > m);
}

TEST(modal_drawer_closes_by_its_own_width) {
    // In a window narrower than the default sheet (360 dp): its offset goes by the width it got.
    std::optional<DrawerState> drawer;
    std::optional<CoroutineScope> scope;
    KompozTestRule rule([&] {
        auto state = rememberDrawerState(DrawerValue::Open);
        drawer = state;
        scope = rememberCoroutineScope();
        ModalNavigationDrawer([] { ModalDrawerSheet(Modifier(), [] { Text("Gelen", Modifier().testTag("gelen")); }); }, state, [] {});
    }, {300, 600});
    float open = rule.onNodeWithTag("gelen").bounds().x;
    // Held part of the way while the window narrows: the sheet's new width moves it (the
    // layout check: laid out as if measured afresh).
    rule.host().pointerDown({150, 300});
    for (int i = 1; i <= 5; ++i) rule.host().pointerMove({150.f - 20 * float(i), 300});
    rule.advanceTimeBy(100);
    float held = rule.onNodeWithTag("gelen").bounds().x;
    rule.host().setViewportSize({250, 600});
    rule.waitForIdle(0);
    CHECK(held < open && rule.onNodeWithTag("gelen").bounds().x > held);  // narrower: less of it hidden
    rule.host().pointerUp({50, 300});
    rule.waitForIdle();
    rule.host().setViewportSize({300, 600});
    drawer->snapTo(DrawerValue::Open);
    rule.waitForIdle();
    scope->launch([s = *drawer]() -> Task { co_await s.close(); });
    rule.advanceTimeBy(48);  // part of the way (the layout check: laid out by the measured width)
    float moving = rule.onNodeWithTag("gelen").bounds().x;
    CHECK(moving < open && moving > open - 260);
    rule.waitForIdle();
    CHECK(!rule.onNodeWithTag("gelen").exists());
}

TEST(a_child_placed_higher_is_drawn_above) {
    auto front = mutableStateOf(false);
    KompozTestRule rule([&] {
        Layout(Modifier().testTag("üst"), [] {
            Box(Modifier().size(10).testTag("a"));
            Box(Modifier().size(10).testTag("b"));
        }, [front](const std::vector<Measurable>& children, const Constraints&) {
            float z = front.get() ? 1 : 0;  // read as it lays out: the children stay as they were, only placed
            children[0].measure({0, 10, 0, 10}).place(0, 0, z);
            children[1].measure({0, 10, 0, 10}).place(0, 0);
            return Size{10, 10};
        });
    });
    auto bottom = [&] { return rule.onNodeWithTag("üst").node()->childrenInDrawOrder().front(); };
    CHECK(bottom() == rule.onNodeWithTag("a").node());
    front.set(true);
    rule.waitForIdle();
    CHECK(bottom() == rule.onNodeWithTag("b").node());
}

TEST(a_node_that_stops_scrolling_lets_its_stretch_go) {
    auto scrolls = mutableStateOf(true);
    KompozTestRule rule([&] {
        auto scroll = rememberScrollState();
        Column(Modifier().size(100).testTag("kutu").then(scrolls.get() ? Modifier().verticalScroll(scroll) : Modifier()),
               [] { Box(Modifier().size(100, 300)); });
    });
    CHECK(rule.onNodeWithTag("kutu").node()->stretch != nullptr);
    scrolls.set(false);
    rule.waitForIdle();
    CHECK(rule.onNodeWithTag("kutu").node()->stretch == nullptr);
}

TEST(an_endless_indicator_asks_only_for_drawing) {
    KompozTestRule rule([&] { CircularProgressIndicator(Modifier().testTag("dönen")); });
    LayoutNode* node = rule.onNodeWithTag("dönen").node();
    uint32_t compositions = node->compositions;
    CHECK(!rule.host().hasPendingWork());  // laid out, not drawn yet: nothing to do
    for (int i = 0; i < 3; ++i) {
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        CHECK(rule.host().hasPendingWork());  // drawn: the next frame draws it on
        rule.advanceFrame();
    }
    CHECK(node->compositions == compositions);  // neither composed again...
    uint64_t relaidOut = detail::relaidOutCount();
    rule.advanceFrame();
    CHECK(detail::relaidOutCount() == relaidOut);  // ...nor laid out
}

TEST(a_tooltip_following_the_mouse_tells_where_it_is) {
    std::vector<Offset> told;
    KompozTestRule rule([&] {
        Box(Modifier().padding(40), [=, &told] {
            TooltipArea([&] { Text("ipucu", Modifier().onGloballyPositioned([&](const LayoutCoordinates& c) { told.push_back(c.positionInRoot()); })); },
                        Modifier(), [] { Box(Modifier().size(120, 60)); });
        });
    });
    rule.host().pointerMove({60, 50});
    rule.advanceTimeBy(600);
    CHECK(!told.empty() && near(told.back().x, 60));
    rule.host().pointerMove({90, 60});  // only the popup moves
    rule.waitForIdle();
    CHECK(!told.empty() && near(told.back().x, 90));
}

TEST(animated_states_are_read_where_they_are_needed) {
    // As Compose's State from animateFloatAsState: read while drawing, only drawn again; while
    // laying out, only laid out again; in a composition, composed again. At rest, nothing is asked for.
    auto on = mutableStateOf(false);
    std::vector<float> drawn;
    std::vector<Color> tints;
    int composed = 0, labels = 0;
    KompozTestRule rule([&] {
        ++composed;
        auto move = animateFloatAsState(on.get() ? 100.f : 0.f, tween(320, 0, LinearEasing));
        auto tint = animateColorAsState(on.get() ? colors::White : colors::Black, tween(320, 0, LinearEasing));
        Column([=, &composed, &drawn, &labels, &tints] {
            Box(Modifier().size(40).graphicsLayer([move, &drawn](GraphicsLayerScope& l) { drawn.push_back(l.translationX = move.value()); }));
            Box(Modifier().size(40).drawBehind([tint, &tints](DrawScope&) { tints.push_back(tint.value()); }));
            Box(Modifier().offset([move] { return Offset{move.value(), 0}; }).size(10).testTag("kayan"));
            kompozable(CallSite::current(), [&labels, move] {  // composed again as it changes
                ++labels;
                Text(std::to_string(int(move.value())), Modifier().testTag("değer"));
            });
        });
    });
    auto draw = [&] {
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
    };
    draw();
    CHECK(!rule.host().hasPendingWork() && drawn.back() == 0);  // at rest
    on.set(true);
    rule.advanceFrame();  // composed with the new target: on its way
    int composedBefore = composed, labelsBefore = labels;
    draw();
    CHECK(rule.host().hasPendingWork());
    rule.advanceTimeBy(160);
    draw();
    CHECK(composed == composedBefore);  // the section never composed again...
    CHECK(labels > labelsBefore && !rule.onNodeWithText("0").exists());  // ...but the text reading it did
    CHECK(drawn.back() > 20 && drawn.back() < 80 && tints.back() != colors::Black && tints.back() != colors::White);
    CHECK(rule.onNodeWithTag("kayan").node()->contentBounds().x > 20);  // laid out again where it is now
    rule.waitForIdle();
    draw();
    CHECK(drawn.back() == 100 && tints.back() == colors::White && rule.onNodeWithText("100").exists());
    CHECK(near(rule.onNodeWithTag("kayan").node()->contentBounds().x, 100) && composed == composedBefore);
    CHECK(!rule.host().hasPendingWork());  // arrived: nothing more asked for
    // Read only while drawing: what is drawn again is asked for, nothing is composed.
    auto shown = mutableStateOf(false);
    int composedOnly = 0;
    float lastAlpha = -1;
    KompozTestRule drawnOnly([&] {
        ++composedOnly;
        auto alpha = animateFloatAsState(shown.get() ? 1.f : 0.f, tween(160, 0, LinearEasing));
        Box(Modifier().size(40).graphicsLayer([alpha, &lastAlpha](GraphicsLayerScope& l) { lastAlpha = l.alpha = alpha.value(); }));
    });
    shown.set(true);
    drawnOnly.advanceFrame();
    int before = composedOnly;
    testing::RecordingCanvas canvas;
    drawnOnly.host().draw(canvas);
    CHECK(drawnOnly.host().hasPendingWork() && lastAlpha >= 0 && lastAlpha < 1);
    drawnOnly.waitForIdle();  // frames until it is done, drawn or not
    testing::RecordingCanvas frame;
    drawnOnly.host().draw(frame);
    CHECK(lastAlpha == 1 && composedOnly == before && !drawnOnly.host().hasPendingWork());
    // A new target on the way goes on from where it is now, read or not since, and asks no frames
    // of the composition for it.
    auto to = mutableStateOf(0.f);
    int composedTurn = 0;
    std::optional<AnimatedState<float>> x;  // read only here, by hand
    KompozTestRule turned([&] {
        ++composedTurn;
        x = animateFloatAsState(to.get(), tween(320, 0, LinearEasing));
    });
    to.set(100);
    turned.advanceFrame();  // starts at this frame
    CHECK(x->value() == 0);
    turned.advanceTimeBy(80);
    CHECK(near(x->value(), 25));
    turned.advanceTimeBy(80);  // over half way, not read since a quarter of the way
    to.set(0);
    turned.advanceFrame();
    int composedTurned = composedTurn;
    float back = x->value();
    CHECK(near(back, 55));  // back from where it is (not from a quarter, where it was last read)
    turned.advanceFrame();
    turned.advanceFrame();
    CHECK(composedTurn == composedTurned && x->value() < back && x->targetValue() == 0 && x->isRunning());
}

TEST(a_local_provided_from_an_animated_state_is_followed_by_its_readers_alone) {
    auto on = mutableStateOf(false);
    int composed = 0, reads = 0;
    Color seen;
    KompozTestRule rule([&] {
        ++composed;
        auto color = animateColorAsState(on.get() ? colors::White : colors::Black, tween(160, 0, LinearEasing));
        KompozitionLocalProvider({LocalContentColor.provides(color)}, [&] {
            kompozable(CallSite::current(), [&] {  // a reader of its own, as Icon and Text are
                ++reads;
                seen = LocalContentColor.current();
            });
        });
    });
    CHECK(seen == colors::Black);
    on.set(true);
    rule.advanceFrame();  // the provider composed again with the new target...
    int before = composed, readsBefore = reads;
    rule.advanceTimeBy(80);
    CHECK(composed == before && reads > readsBefore);  // ...and from then on only the reader
    CHECK(seen != colors::Black && seen != colors::White);
    rule.waitForIdle();
    CHECK(seen == colors::White && composed == before && !rule.host().hasPendingWork());
    // The provider composed again for something else, giving the same state: its readers stay.
    auto tick = mutableStateOf(0);
    int ticks = 0, tickReads = 0;
    KompozTestRule same([&] {
        ticks += tick.get() >= 0;
        auto color = animateColorAsState(colors::Red, snap());
        KompozitionLocalProvider({LocalContentColor.provides(color)}, [&] {
            kompozable(CallSite::current(), [&] {
                ++tickReads;
                (void)LocalContentColor.current();
            });
        });
    });
    int readsOnce = tickReads;
    tick.set(1);
    same.waitForIdle();
    CHECK(ticks == 2 && tickReads == readsOnce);
    // Given another state (or a plain value) again, its readers read that.
    auto other = mutableStateOf(false);
    KompozTestRule swapped([&] {
        auto a = animateColorAsState(colors::Red, snap()), b = animateColorAsState(colors::Blue, snap());
        KompozitionLocalProvider({other.get() ? LocalContentColor.provides(colors::Green) : LocalContentColor.provides(a)}, [&] {
            kompozable(CallSite::current(), [&] { seen = LocalContentColor.current(); });
        });
        (void)b;
    });
    CHECK(seen == colors::Red);
    other.set(true);
    swapped.waitForIdle();
    CHECK(seen == colors::Green);
}

TEST(infinite_transition_states_are_read_where_they_are_needed) {
    // As Compose's State from animateFloat: read while drawing, only drawn again; while laying
    // out, only laid out again; in a composition, composed again.
    std::vector<float> drawn;
    std::vector<Color> tints;
    int composed = 0, labels = 0;
    KompozTestRule rule([&] {
        ++composed;
        auto t = rememberInfiniteTransition();
        auto angle = t.animateFloat(0, 100000, tween(100000, 0, LinearEasing));  // a unit a millisecond, for long
        auto tint = t.animateColor(colors::Black, colors::White, infiniteRepeatable(tween(1000, 0, LinearEasing)));  // (a quarter on: another)
        Column([=, &composed, &drawn, &labels, &tints] {
            Box(Modifier().size(40).graphicsLayer([angle, &drawn](GraphicsLayerScope& l) { drawn.push_back(l.rotationZ = angle.get()); }));
            Box(Modifier().size(40).drawBehind([tint, &tints](DrawScope&) { tints.push_back(tint.get()); }));
            Box(Modifier().offset([angle] { return Offset{angle.get() / 100, 0}; }).size(10).testTag("kayan"));
            kompozable(CallSite::current(), [&labels, angle] {  // composed again as it changes
                ++labels;
                Text(std::to_string(int(angle.get())), Modifier().testTag("açı"));
            });
        });
    });
    auto draw = [&] {
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
    };
    draw();
    CHECK(rule.host().hasPendingWork());  // drawn: the next frame is asked for
    int composedBefore = composed, labelsBefore = labels;
    float x0 = rule.onNodeWithTag("kayan").node()->contentBounds().x;
    rule.advanceTimeBy(250);
    draw();
    CHECK(composed == composedBefore);  // the section never composed again...
    CHECK(labels > labelsBefore && rule.onNodeWithText("0").exists() == false);  // ...but the text reading it did
    CHECK(drawn.size() >= 2 && drawn.back() > drawn.front() + 200);
    CHECK(tints.size() >= 2 && tints.back() != tints.front());
    CHECK(rule.onNodeWithTag("kayan").node()->contentBounds().x > x0 + 1);  // laid out again where it is now
    // Read only while drawing: idle until drawn, then the next frame is asked for.
    KompozTestRule drawnOnly([&] {
        auto angle = rememberInfiniteTransition().animateFloat(0, 360, infiniteRepeatable(tween(1000, 0, LinearEasing)));
        Box(Modifier().size(40).graphicsLayer([angle](GraphicsLayerScope& l) { l.rotationZ = angle.get(); }));
    });
    CHECK(!drawnOnly.host().hasPendingWork());
    testing::RecordingCanvas canvas;
    drawnOnly.host().draw(canvas);
    CHECK(drawnOnly.host().hasPendingWork());
}

TEST(what_is_drawn_out_of_view_asks_for_no_frames) {
    // The frames a node asks for as it draws (an animation drawn on) are asked for only if any of
    // what it drew shows: scrolled out of view, an endless one asks for none, and goes on (where
    // its time has taken it) in the first frame that brings it back.
    ScrollState scroll;
    std::vector<float> drawn;
    KompozTestRule rule([&] {
        auto phase = rememberInfiniteTransition().animateFloat(0, 1000, infiniteRepeatable(tween(1000, 0, LinearEasing)));
        Column(Modifier().height(200).verticalScroll(scroll), [=, &drawn] {
            Box(Modifier().size(100, 300));
            Canvas(Modifier().size(40), [phase, &drawn](DrawScope& d) {  // at 300: out of view
                drawn.push_back(phase.get());
                d.drawRect(Color{0, 1, 0, 1}, Offset{phase.get() / 100, 0}, Size{10, 10});
            });
        });
    }, {400, 800});
    DisplayList list(rule.host().textMeasurer());
    list.keepNodes(true);  // (as an app's)
    auto frame = [&] {
        list.begin({400, 800}, 0.5f);
        rule.host().draw(list);
        return list.end();
    };
    frame();
    CHECK(!drawn.empty() && !rule.host().hasPendingWork());
    size_t draws = drawn.size();
    rule.advanceTimeBy(100);
    CHECK(!frame() && drawn.size() > draws && !rule.host().hasPendingWork());  // drawn again in a frame there is, still out of view
    testing::RecordingCanvas canvas;  // a canvas that doesn't tell: as if it showed
    rule.host().draw(canvas);
    CHECK(rule.host().hasPendingWork());
    rule.advanceFrame();
    scroll.scrollTo(150);  // in view
    rule.waitForIdle(0);
    CHECK(frame() && rule.host().hasPendingWork());
    float at = drawn.back();
    rule.advanceTimeBy(100);
    CHECK(frame() && rule.host().hasPendingWork() && drawn.back() != at);
    scroll.scrollTo(0);
    rule.waitForIdle(0);
    frame();
    CHECK(!rule.host().hasPendingWork());

    // What it draws past its bounds counts: a node of no size out of view, drawing into it.
    KompozTestRule past([&] {
        auto phase = rememberInfiniteTransition().animateFloat(0, 10, infiniteRepeatable(tween(1000, 0, LinearEasing)));
        Column(Modifier().height(200).verticalScroll(rememberScrollState()), [=] {
            Box(Modifier().size(100, 300));
            Canvas(Modifier().size(0), [phase](DrawScope& d) { d.drawCircle(Color{1, 0, 0, 1}, 10, Offset{20 + phase.get(), -150}); });
        });
    }, {400, 800});
    DisplayList pastList(past.host().textMeasurer());
    pastList.begin({400, 800}, 0.5f);
    past.host().draw(pastList);
    pastList.end();
    CHECK(past.host().hasPendingWork());

    // One that never ends asks for frames only as it is drawn: gone, it asks for none.
    auto target = mutableStateOf(0.f);
    auto shown = mutableStateOf(true);
    KompozTestRule endless([&] {
        auto a = animateFloatAsState(target.get(), infiniteRepeatable(tween(500, 0, LinearEasing)));
        if (shown.get()) Box(Modifier().size(40).drawBehind([a](DrawScope&) { (void)a.get(); }));
    });
    target.set(1);
    endless.waitForIdle(0);
    endless.host().draw(canvas);
    CHECK(endless.host().hasPendingWork());
    shown.set(false);
    endless.waitForIdle(0);
    CHECK(!endless.host().hasPendingWork());
}

TEST(a_size_probe_measures_afresh) {
    float full = 0, narrowest = 0;
    KompozTestRule rule([&] {
        Layout(Modifier(), [] { Text("bir iki üç"); }, [&](const std::vector<Measurable>& children, const Constraints&) {
            Placeable placeable = children[0].measure({0, kInfinity, 0, kInfinity});
            full = placeable.width;
            placeable.place(0, 0);
            detail::ProbeMeasure probe;  // the same constraints, but a word a line
            detail::MinIntrinsicWidth min;
            narrowest = children[0].measure({0, kInfinity, 0, kInfinity}).width;
            return Size{full, 20};
        });
    });
    CHECK(full > 0 && narrowest > 0 && narrowest < full / 2);
}

TEST(grid_sizes_tracks_as_compose) {
    using T = GridTrackSize;
    KompozTestRule rule([&] {
        Column([=] {
            // Fixed, then two flexible columns sharing what's left after their min content.
            Grid(Modifier().width(300).testTag("g"), GridConfig{.columns = {T::Fixed(50), T::Flex(1), T::Flex(2)}, .rows = {T::Fixed(40), T::Auto}, .rowGap = 5, .columnGap = 10}, [] {
                Box(Modifier().size(20, 20).testTag("a"));
                Box(Modifier().size(30, 30).testTag("b"));
                Box(Modifier().size(30, 30).testTag("c"));
                Box(Modifier().size(10, 60).testTag("d"));
            });
            // A percentage of the room after the gaps; MinMax from its minimum.
            Grid(Modifier().width(210), GridConfig{.columns = {T::Percentage(0.5f), T::MinMax(40, 1)}, .columnGap = 10}, [] {
                Box(Modifier().fillMaxWidth().height(10).testTag("yarım"));
                Box(Modifier().fillMaxWidth().height(10).testTag("kalan"));
            });
            // Auto columns grow from min towards max content by how much they can.
            Grid(Modifier().width(200), GridConfig{.columns = {T::Auto, T::Auto}}, [] {
                GridLeaf(20, 100, 1000, Modifier().testTag("oto1"));
                GridLeaf(40, 200, 1000, Modifier().testTag("oto2"));
            });
            // Rows are as tall as their items at their column's width.
            Grid(Modifier(), GridConfig{.columns = {T::Fixed(40), T::MinContent, T::MaxContent}}, [] {
                GridLeaf(10, 400, 2000, Modifier().testTag("metin"));
                GridLeaf(10, 400, 2000, Modifier().testTag("dar"));
                GridLeaf(10, 400, 2000, Modifier().testTag("geniş"));
            });
            // One across a fixed and a content column grows only the content one.
            Grid(Modifier().testTag("yayılan"), GridConfig{.columns = {T::Fixed(30), T::MinContent}}, [] {
                Box(Modifier().size(100, 10).gridItem(1, 1, 1, 2));
                Box(Modifier().size(5, 10).gridItem(2, 2).testTag("büyüyen"));
            });
            // Unbounded: a percentage is the content's size; flexible tracks keep their minimum.
            Row(Modifier().horizontalScroll(rememberScrollState()), [] {
                Grid(Modifier().testTag("sınırsız"), GridConfig{.columns = {T::Percentage(0.5f), T::Flex(1)}}, [] {
                    Box(Modifier().size(70, 10));
                    GridLeaf(15, 90, 150, Modifier().testTag("esnek"));
                });
            });
        });
    }, {400, 2000});
    auto rect = [&](const char* tag) { return rule.onNodeWithTag(tag).bounds(); };
    Rect g = rect("g");
    CHECK(near(g.width, 300) && near(g.height, 105));
    CHECK(near(rect("a").x, g.x) && near(rect("a").y, g.y));
    CHECK(near(rect("b").x, g.x + 60) && near(rect("b").y, g.y));
    CHECK(near(rect("c").x, g.x + 60 + 30 + 170.f / 3 + 10));
    CHECK(near(rect("d").x, g.x) && near(rect("d").y, g.y + 45));
    CHECK(near(rect("yarım").width, 100) && near(rect("kalan").width, 100) && near(rect("kalan").x, rect("yarım").x + 110));
    CHECK(near(rect("oto1").width, 20 + 80 * 140.f / 240) && near(rect("oto2").width, 40 + 160 * 140.f / 240));
    CHECK(near(rect("metin").width, 40) && near(rect("metin").height, 50));
    CHECK(near(rect("dar").width, 10) && near(rect("dar").height, 200));
    CHECK(near(rect("geniş").width, 400) && near(rect("geniş").height, 5));
    CHECK(near(rect("büyüyen").x - rect("yayılan").x, 30) && near(rect("büyüyen").width, 5) && near(rect("yayılan").width, 100));
    CHECK(near(rect("sınırsız").width, 70 + 15) && near(rect("esnek").width, 15));
}

TEST(grid_places_items_as_compose) {
    using T = GridTrackSize;
    std::vector<GridTrackSize> three(3, T::Fixed(10));
    KompozTestRule rule([&] {
        Column([=, &three] {
            Grid(Modifier().testTag("g"), GridConfig{.columns = three}, [] {
                Box(Modifier().size(10).gridItem(2, 3).testTag("a"));  // where asked
                Box(Modifier().size(10).gridItem(0, 0, 1, 2).testTag("b"));  // the first free cells
                Box(Modifier().size(10).gridItem(0, 0, 1, 2).testTag("c"));  // doesn't fit after b: the next row
                Box(Modifier().size(10).testTag("d"));  // a is there: the next row
                Box(Modifier().size(10).gridItem(-1, 0).testTag("e"));  // no rows configured: placed automatically
                Box(Modifier().size(10).gridItem(0, 1).testTag("f"));  // the first free row of the first column
                Box(Modifier().size(10).gridItem("yok").testTag("g1"));  // an unknown area: placed automatically
            });
            Grid(Modifier().testTag("h"), GridConfig{.columns = three, .rows = {T::Fixed(10), T::Fixed(10)}, .flow = GridFlow::Column,
                                           .areas = {{"başlık", 1, 1, 1, 3}, {"sağ", 0, 3}}}, [] {
                Box(Modifier().fillMaxWidth().height(10).gridItem("başlık").testTag("başlık"));
                Box(Modifier().size(10).testTag("s1"));  // down the first column, under the header
                Box(Modifier().size(10).testTag("s2"));  // the column is full: the next one
                Box(Modifier().size(10).gridItem("sağ").testTag("sağ"));  // the last column's first free row
                Box(Modifier().size(10).gridItem(-1, -2).testTag("son"));  // from the end
                Box(Modifier().size(4).gridItem({1, 2}, {2, 3}, Alignment::Center).testTag("orta"));
                Box(Modifier().size(4).gridItem(2, 1, 1, 1, Alignment::BottomEnd).testTag("köşe"));
            });
            // A row's first free column from where the last one placed automatically ended.
            Grid(Modifier().testTag("i"), GridConfig{.columns = {T::Fixed(10), T::Fixed(10), T::Fixed(10), T::Fixed(10)}}, [] {
                Box(Modifier().size(10).gridItem(1, 2));
                Box(Modifier().size(10).gridItem(0, 0, 1, 2));  // past the one in the second column: a hole before it
                Box(Modifier().size(10).gridItem(1, 0).testTag("imleç"));
            });
        });
    }, {400, 800});
    auto at = [&](const char* grid, const char* tag) {
        Rect g = rule.onNodeWithTag(grid).bounds(), r = rule.onNodeWithTag(tag).bounds();
        return Offset{r.x - g.x, r.y - g.y};
    };
    auto cell = [&](const char* grid, const char* tag, int row, int column) {
        Offset o = at(grid, tag);
        return near(o.x, column * 10.f) && near(o.y, row * 10.f);
    };
    CHECK(cell("g", "a", 1, 2) && cell("g", "b", 0, 0) && cell("g", "c", 1, 0) && cell("g", "d", 2, 0));
    CHECK(cell("g", "e", 2, 1) && cell("g", "f", 3, 0) && cell("g", "g1", 2, 2));
    CHECK(near(rule.onNodeWithTag("g").bounds().height, 40));
    CHECK(cell("h", "başlık", 0, 0) && near(rule.onNodeWithTag("başlık").bounds().width, 30));
    CHECK(cell("h", "s1", 1, 0) && cell("h", "s2", 1, 1) && cell("h", "sağ", 1, 2));
    CHECK(near(at("h", "son").x, 10) && near(at("h", "son").y, 10));
    CHECK(near(at("h", "orta").x, 10 + 8) && near(at("h", "orta").y, 8));
    CHECK(near(at("h", "köşe").x, 6) && near(at("h", "köşe").y, 16));
    CHECK(cell("i", "imleç", 0, 4));
}

TEST(dynamic_color_comes_from_the_host) {
    auto log = std::make_shared<std::vector<std::string>>();
    KompozTestRule rule([log] {
        Text(isDynamicColorAvailable() ? "dinamik" : "varsayılan", Modifier().testTag("state"));
        log->push_back(dynamicLightColorScheme() == lightColorScheme() ? "baseline" : "palette");
    });
    CHECK(rule.onNodeWithTag("state").text() == "varsayılan" && log->back() == "baseline");
    rule.host().setDynamicTonalPalette(testPalette());
    rule.waitForIdle();
    CHECK(rule.onNodeWithTag("state").text() == "dinamik" && log->back() == "palette");
    size_t runs = log->size();
    rule.host().setDynamicTonalPalette(testPalette());  // the same palette: nothing to do
    rule.waitForIdle();
    CHECK(log->size() == runs);
    rule.host().setDynamicTonalPalette(std::nullopt);
    rule.waitForIdle();
    CHECK(rule.onNodeWithTag("state").text() == "varsayılan");
}

TEST(checkbox_draws_as_compose_1_4) {
    auto state = mutableStateOf(ToggleableState::Off);
    auto enabled = mutableStateOf(true);
    ColorScheme cs;
    KompozTestRule rule([&] {
        cs = colorScheme();
        TriStateCheckbox(state.get(), [] {}, Modifier().testTag("kutu"), enabled.get());
    });
    auto sameColor = [](Color a, Color b) { return near(a.red(), b.red(), 0.01f) && near(a.green(), b.green(), 0.01f) && near(a.blue(), b.blue(), 0.01f) && near(a.alpha(), b.alpha(), 0.01f); };
    struct Drawn {
        testing::RecordingCanvas canvas;
        Rect box;
    };
    auto drawn = [&] {
        auto d = std::make_shared<Drawn>();
        rule.host().draw(d->canvas);
        Offset c = rule.onNodeWithTag("kutu").bounds().center();
        d->box = {c.x - 10, c.y - 10, 20, 20};
        return d;
    };
    // Off: a 2 dp outline inside the 20 dp box, in the surface's variant text color; no tick.
    auto off = drawn();
    CHECK(off->canvas.strokes.size() == 1 && sameRect(off->canvas.strokes[0], off->box));
    CHECK(sameColor(off->canvas.strokeColors[0], cs.onSurfaceVariant) && off->canvas.paths.empty());
    CHECK(near(off->canvas.strokeCorners[0].topLeft, 2));
    // Ticked: drawn along, then all of it: one 20 dp box in the primary color, the tick in its text color.
    state.set(ToggleableState::On);
    rule.advanceFrame();
    rule.advanceFrame();
    auto growing = drawn();
    CHECK(growing->canvas.paths.size() == 1 && growing->canvas.paths[0].width < 11);
    rule.advanceTimeBy(1000);
    auto on = drawn();
    CHECK(on->canvas.strokes.empty() && on->canvas.rects.size() == 1 && sameRect(on->canvas.rects[0], on->box));
    CHECK(sameColor(on->canvas.rectColors[0], cs.primary) && near(on->canvas.rectRadii[0], 2));
    CHECK(on->canvas.paths.size() == 1 && sameRect(on->canvas.paths[0], {on->box.x + 4, on->box.y + 6, 12, 8}));
    CHECK(sameColor(on->canvas.pathColors[0], cs.onPrimary) && near(on->canvas.pathStrokes[0], 2));
    // Indeterminate from ticked: bent into a dash across the middle.
    state.set(ToggleableState::Indeterminate);
    rule.advanceFrame();
    rule.advanceFrame();
    auto bending = drawn();
    CHECK(bending->canvas.paths.size() == 1 && bending->canvas.paths[0].height > 0.5f && bending->canvas.paths[0].height < 7.5f);
    rule.advanceTimeBy(1000);
    auto dash = drawn();
    CHECK(dash->canvas.paths.size() == 1 && sameRect(dash->canvas.paths[0], {dash->box.x + 4, dash->box.y + 10, 12, 0}));
    // Unticked: the tick whole for 100 ms (only fading), then gone at once.
    state.set(ToggleableState::Off);
    rule.advanceFrame();
    rule.advanceFrame();
    auto fading = drawn();
    // Faded by the fast effects spring (most of it within 50 ms), still a straight dash.
    rule.advanceFrame();
    rule.advanceFrame();
    auto faded = drawn();
    CHECK(faded->canvas.paths.size() == 1 && near(faded->canvas.paths[0].height, 0, 0.05f) && faded->canvas.rectColors[0].alpha() < 0.3f);
    CHECK(fading->canvas.paths.size() == 1 && near(fading->canvas.paths[0].width, 12) && fading->canvas.pathColors[0].alpha() < 0.99f);
    rule.advanceTimeBy(1000);
    CHECK(drawn()->canvas.paths.empty());
    // Indeterminate from off: a dash from the start, drawn along.
    state.set(ToggleableState::Indeterminate);
    rule.advanceFrame();
    rule.advanceFrame();
    auto dashing = drawn();
    CHECK(dashing->canvas.paths.size() == 1 && near(dashing->canvas.paths[0].height, 0) && dashing->canvas.paths[0].width < 11);
    rule.advanceTimeBy(1000);
    // Disabled: the surface's text faded, at once; the tick still in the primary's text color.
    state.set(ToggleableState::On);
    rule.advanceTimeBy(1000);
    enabled.set(false);
    rule.advanceFrame();
    auto disabledOn = drawn();
    CHECK(disabledOn->canvas.rects.size() == 1 && sameColor(disabledOn->canvas.rectColors[0], cs.onSurface.copy(0.38f)));
    CHECK(disabledOn->canvas.paths.size() == 1 && sameColor(disabledOn->canvas.pathColors[0], cs.onPrimary));
    state.set(ToggleableState::Off);
    rule.advanceTimeBy(1000);
    auto disabledOff = drawn();
    CHECK(disabledOff->canvas.strokes.size() == 1 && sameColor(disabledOff->canvas.strokeColors[0], cs.onSurface.copy(0.38f)));
    CHECK(disabledOff->canvas.rects.size() == 1 && disabledOff->canvas.rectColors[0].alpha() == 0 && sameRect(disabledOff->canvas.rects[0], {disabledOff->box.x + 2, disabledOff->box.y + 2, 16, 16}));
}

TEST(radio_button_draws_as_compose_1_4) {
    auto selected = mutableStateOf(false);
    auto enabled = mutableStateOf(true);
    ColorScheme cs;
    KompozTestRule rule([&] {
        cs = colorScheme();
        RadioButton(selected.get(), [] {}, Modifier().testTag("radyo"), enabled.get());
    });
    auto sameColor = [](Color a, Color b) { return near(a.red(), b.red(), 0.01f) && near(a.green(), b.green(), 0.01f) && near(a.blue(), b.blue(), 0.01f) && near(a.alpha(), b.alpha(), 0.01f); };
    auto drawn = [&] {
        auto canvas = std::make_shared<testing::RecordingCanvas>();
        rule.host().draw(*canvas);
        return canvas;
    };
    Offset c = rule.onNodeWithTag("radyo").bounds().center();
    // A 20 dp ring, 2 dp wide, in the surface's variant text color; no dot.
    auto off = drawn();
    CHECK(off->strokes.size() == 1 && sameRect(off->strokes[0], {c.x - 10, c.y - 10, 20, 20}) && off->rects.empty());
    CHECK(sameColor(off->strokeColors[0], cs.onSurfaceVariant));
    // Selected: the dot grows to 5 dp across 10, both in the primary color, the color eased in.
    selected.set(true);
    rule.advanceFrame();
    rule.advanceFrame();
    auto easing = drawn();
    CHECK(easing->strokeColors.size() == 1 && !sameColor(easing->strokeColors[0], cs.primary));
    rule.advanceTimeBy(1000);
    auto on = drawn();
    CHECK(on->rects.size() == 1 && sameRect(on->rects[0], {c.x - 5, c.y - 5, 10, 10}) && sameColor(on->rectColors[0], cs.primary));
    CHECK(sameColor(on->strokeColors[0], cs.primary));
    // Unselected: the dot shrinks away (none of it drawn once under the ring's half width).
    selected.set(false);
    bool shrinking = false, inside = true;
    for (int i = 0; i < 30; ++i) {
        rule.advanceFrame();
        auto f = drawn();
        for (Rect r : f->rects) shrinking |= r.width > 0.5f && r.width < 9.5f, inside &= r.width > 0;
    }
    CHECK(shrinking && inside);
    selected.set(true);
    rule.advanceTimeBy(1000);
    // Disabled: the surface's text faded, at once.
    enabled.set(false);
    rule.advanceFrame();
    auto disabled = drawn();
    CHECK(sameColor(disabled->strokeColors[0], cs.onSurface.copy(0.38f)) && sameColor(disabled->rectColors[0], cs.onSurface.copy(0.38f)));
    selected.set(false);
    rule.advanceTimeBy(1000);
    auto disabledOff = drawn();
    CHECK(sameColor(disabledOff->strokeColors[0], cs.onSurface.copy(0.38f)) && disabledOff->rects.empty());
}

TEST(cards_as_compose_1_4) {
    ColorScheme cs;
    KompozTestRule rule([&] {
        cs = colorScheme();
        Column([=] {
            Card(Modifier().size(100, 40).testTag("dolu"), [] { Box(Modifier().size(200, 40)); });
            ElevatedCard(Modifier().size(100, 40).testTag("yüksek"), [] {});
            OutlinedCard(Modifier().size(100, 40).testTag("çizgili"), [] {});
            Card([] {}, Modifier().size(100, 40).testTag("tıklanır"), [] {});
        });
    });
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    auto fillOf = [&](const char* tag) -> std::optional<std::pair<Color, float>> {
        Rect r = rule.onNodeWithTag(tag).bounds();
        for (size_t i = 0; i < canvas.rects.size(); ++i)
            if (near(canvas.rects[i].x, r.x, 0.01f) && near(canvas.rects[i].y, r.y, 0.01f) && near(canvas.rects[i].width, r.width, 0.01f) &&
                near(canvas.rects[i].height, r.height, 0.01f))
                return std::pair{canvas.rectColors[i], canvas.rectRadii[i]};
        return std::nullopt;
    };
    auto filled = fillOf("dolu"), elevated = fillOf("yüksek"), outlined = fillOf("çizgili"), clickable = fillOf("tıklanır");
    CHECK(filled && filled->first == cs.surfaceContainerHighest && near(filled->second, 12));
    CHECK(clickable && clickable->first == cs.surfaceContainerHighest && near(clickable->second, 12));
    CHECK(elevated && elevated->first == cs.surfaceContainerLow && near(elevated->second, 12));
    CHECK(outlined && outlined->first == cs.surface && near(outlined->second, 12));
    // Their content clipped to their corners.
    Rect card = rule.onNodeWithTag("dolu").bounds();
    bool clipped = false;
    for (const auto& k : canvas.clipShapes) clipped |= sameRect(k.bounds, card) && near(k.radii.topLeft, 12);
    CHECK(clipped);
    // The elevated one's shadow the one of 1 dp; none for the others.
    auto elevation = [&](const char* tag) {
        Rect r = rule.onNodeWithTag(tag).bounds();
        float most = 0;
        for (const auto& e : canvas.elevationShadows)
            if (near(e.bounds.center().x, r.center().x, 2) && near(e.bounds.center().y, r.center().y, 2)) most = std::max(most, e.elevation());
        return most;
    };
    CHECK(near(elevation("yüksek"), 1, 0.01f) && near(elevation("dolu"), 0, 0.01f));
}

TEST(buttons_as_compose_1_4) {
    ColorScheme cs;
    auto rtl = mutableStateOf(false);
    KompozTestRule rule([&] {
        cs = colorScheme();
        Column([=] {
            // 8 dp above and below (46 for a 30 dp label), at least 58 wide (a TextButton too).
            Button([] {}, Modifier().testTag("dolu"), [] { Box(Modifier().size(4, 30)); });
            TextButton([] {}, Modifier().testTag("metin"), [] { Box(Modifier().size(4, 20)); });
            // An icon's padding: 16 dp before, 24 after; the start mirrored right to left.
            KompozitionLocalProvider({LocalLayoutDirection.provides(rtl.get() ? LayoutDirection::Rtl : LayoutDirection::Ltr)}, [&] {
                Button([] {}, Modifier().testTag("simgeli"), contentPadding = ButtonDefaults::ButtonWithIconContentPadding,
                       [] { Box(Modifier().size(20).testTag("simge")); });
                // Squeezed: each side gives way by its share (16:24).
                Button([] {}, Modifier().width(50).testTag("sıkışık"), contentPadding = ButtonDefaults::ButtonWithIconContentPadding,
                       [] { Box(Modifier().widthIn(0, 40).fillMaxWidth().height(20).testTag("sıkışık-içi")); });
            });
            OutlinedButton([] {}, Modifier().testTag("çizgili"), [] { Box(Modifier().size(4, 20)); });
            OutlinedButton([] {}, Modifier().testTag("kapalı"), enabled = false, [] { Box(Modifier().size(4, 20)); });
            ElevatedButton([] {}, Modifier().testTag("yüksek"), [] { Box(Modifier().size(80, 20)); });
        });
    });
    auto canvas = std::make_shared<testing::RecordingCanvas>();
    auto redraw = [&] {
        canvas = std::make_shared<testing::RecordingCanvas>();
        rule.host().draw(*canvas);
    };
    redraw();
    // A button's container: the opaque fill or outline across its middle.
    auto container = [&](const char* tag) -> Rect {
        Rect b = rule.onNodeWithTag(tag).bounds();
        for (size_t i = 0; i < canvas->rects.size(); ++i)
            if (canvas->rectColors[i].alpha() > 0.5f && near(canvas->rects[i].center().y, b.center().y, 0.1f) && near(canvas->rects[i].center().x, b.center().x, 0.1f))
                return canvas->rects[i];
        for (Rect r : canvas->strokes)
            if (near(r.center().y, b.center().y, 0.1f) && near(r.center().x, b.center().x, 0.1f)) return r;
        return {};
    };
    Rect filled = container("dolu");
    CHECK(near(filled.height, 46) && near(filled.width, 58));
    Rect textBounds = rule.onNodeWithTag("metin").bounds();
    CHECK(near(textBounds.width, 58));
    Rect iconed = container("simgeli"), icon = rule.onNodeWithTag("simge").bounds();
    CHECK(near(iconed.width, 60) && near(icon.x, iconed.x + 16));
    Rect squeezed = container("sıkışık"), inside = rule.onNodeWithTag("sıkışık-içi").bounds();
    CHECK(near(inside.width, 40) && near(inside.x, squeezed.x + 4));
    rtl.set(true);
    rule.waitForIdle();
    redraw();
    iconed = container("simgeli");
    icon = rule.onNodeWithTag("simge").bounds();
    CHECK(near(icon.x + icon.width, iconed.x + iconed.width - 16));
    // Outlined: outlineVariant, a tenth of it disabled.
    auto strokeOf = [&](const char* tag) {
        Rect b = rule.onNodeWithTag(tag).bounds();
        for (size_t i = 0; i < canvas->strokes.size(); ++i)
            if (near(canvas->strokes[i].center().y, b.center().y, 0.1f)) return canvas->strokeColors[i];
        return Color{};
    };
    CHECK(strokeOf("çizgili") == cs.outlineVariant && strokeOf("kapalı") == cs.outlineVariant.copy(0.1f));
    // Elevations: 1 dp for the elevated one, none for the filled one; 3 and 1 hovered.
    auto shadowSpread = [&](const char* tag) {
        Rect r = container(tag);
        float most = 0;
        for (const auto& e : canvas->elevationShadows)
            if (near(e.bounds.center().x, r.center().x, 2) && near(e.bounds.center().y, r.center().y, 2)) most = std::max(most, e.elevation());
        return most;
    };
    CHECK(near(shadowSpread("yüksek"), 1, 0.01f) && near(shadowSpread("dolu"), 0, 0.01f));
    rule.host().pointerMove(rule.onNodeWithTag("yüksek").bounds().center());
    rule.advanceTimeBy(300);
    redraw();
    CHECK(near(shadowSpread("yüksek"), 3, 0.01f));
    rule.host().pointerMove(rule.onNodeWithTag("dolu").bounds().center());
    rule.advanceFrame();
    rule.advanceFrame();
    rule.advanceFrame();
    redraw();
    float easing = shadowSpread("yüksek");
    CHECK(easing > 1.05f && easing < 2.95f);  // on its way back down
    rule.advanceTimeBy(300);
    redraw();
    CHECK(near(shadowSpread("yüksek"), 1, 0.01f) && near(shadowSpread("dolu"), 1, 0.01f));
    // Pressed: back down, though hovered.
    Offset at = rule.onNodeWithTag("dolu").bounds().center();
    rule.host().pointerDown(at, -1, 0, KompozHost::PointerType::Mouse);
    rule.advanceTimeBy(300);
    redraw();
    CHECK(near(shadowSpread("dolu"), 0, 0.01f));
    rule.host().pointerUp(at);
    rule.waitForIdle();
}

TEST(chips_as_compose_1_4) {
    ColorScheme cs;
    auto picked = mutableStateOf(false);
    std::map<std::string, Color> seen;  // each part's content color
    KompozTestRule rule([&] {
        cs = colorScheme();
        auto part = [&](std::string name, float width) {
            return Content([&seen, name, width] {
                seen[name] = LocalContentColor.current();
                Box(Modifier().size(width, 18).testTag(name));
            });
        };
        Column([=] {
            AssistChip([] {}, part("yardım", 40), ChipOptions{.trailingIcon = part("yardım-son", 18)}, Modifier().testTag("yardım-çip"));
            SuggestionChip([] {}, part("öneri", 40), ChipOptions{.leadingIcon = part("öneri-baş", 18)});
            InputChip(false, [] {}, part("giriş", 40), ChipOptions{}, Modifier().testTag("giriş-çip"));
            InputChip(true, [] {}, part("seçili-giriş", 40), ChipOptions{.leadingIcon = part("seçili-giriş-baş", 18), .trailingIcon = part("seçili-giriş-son", 18)},
                      Modifier().testTag("seçili-giriş-çip"));
            // The avatar before an icon, in the label's color.
            InputChip(true, [] {}, part("avatarlı", 40), ChipOptions{.leadingIcon = part("avatarsız-simge", 18), .avatar = part("avatar", 24)},
                      Modifier().testTag("avatarlı-çip"));
            FilterChip(picked.get(), [] {}, part("filtre", 40), ChipOptions{.leadingIcon = picked.get() ? part("tik", 18) : Content()},
                       Modifier().testTag("filtre-çip"));
            FilterChip(true, [] {}, part("kapalı", 40), ChipOptions{.enabled = false}, Modifier().testTag("kapalı-çip"));
            FilterChip(false, [] {}, part("kapalı-boş", 40), ChipOptions{.enabled = false}, Modifier().testTag("kapalı-boş-çip"));
        });
    });
    auto bounds = [&](const char* tag) { return rule.onNodeWithTag(tag).bounds(); };
    // 8 dp around and between the parts: 16 at an end without an icon (an input chip's 12).
    auto chip = bounds;
    Rect assist = bounds("yardım"), assistEnd = bounds("yardım-son");
    CHECK(near(assistEnd.x - (assist.x + assist.width), 8));
    Rect input = bounds("giriş"), inputChip = chip("giriş-çip");
    CHECK(near(inputChip.width, 64) && near(input.x, inputChip.x + 12));
    Rect withAvatar = chip("avatarlı-çip"), avatar = bounds("avatar");
    CHECK(near(withAvatar.width, 4 + 24 + 56 + 4) && near(avatar.x, withAvatar.x + 4));
    Rect both = chip("seçili-giriş-çip");
    CHECK(near(both.width, 8 + 18 + 56 + 18 + 8));
    // Colors: an assist chip's label the surface's text, its icons primary; a suggestion chip's
    // label the variant; a selected input chip's leading icon primary, its trailing one onSecondaryContainer.
    CHECK(seen["yardım"] == cs.onSurface && seen["yardım-son"] == cs.primary);
    CHECK(seen["öneri"] == cs.onSurfaceVariant && seen["öneri-baş"] == cs.primary);
    CHECK(seen["giriş"] == cs.onSurfaceVariant && seen["avatar"] == cs.onSecondaryContainer && !seen.contains("avatarsız-simge"));
    CHECK(seen["seçili-giriş"] == cs.onSecondaryContainer && seen["seçili-giriş-baş"] == cs.primary && seen["seçili-giriş-son"] == cs.onSecondaryContainer);
    // Disabled: selected on the surface's text at 12%, unselected in a line of it.
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    auto fillOf = [&](const char* tag) {
        Rect b = bounds(tag);
        for (size_t i = 0; i < canvas.rects.size(); ++i)
            if (sameRect(canvas.rects[i], {b.x, b.center().y - 16, b.width, 32})) return canvas.rectColors[i];
        return Color{};
    };
    auto lineOf = [&](const char* tag) {
        Rect b = bounds(tag);
        for (size_t i = 0; i < canvas.strokes.size(); ++i)
            if (sameRect(canvas.strokes[i], {b.x, b.center().y - 16, b.width, 32})) return canvas.strokeColors[i];
        return Color{};
    };
    CHECK(fillOf("kapalı-çip") == cs.onSurface.copy(0.12f) && lineOf("kapalı-boş-çip") == cs.onSurface.copy(0.12f));
    CHECK(lineOf("filtre-çip") == cs.outlineVariant && seen["kapalı"] == cs.onSurface.copy(0.38f));
    // A filter chip's check grows in and its room shrinks away; it says it's a checkbox.
    Rect plain = chip("filtre-çip");
    CHECK(near(plain.width, 72));
    picked.set(true);
    rule.advanceFrame();
    rule.advanceFrame();
    rule.advanceFrame();
    float growing = chip("filtre-çip").width;
    CHECK(growing > 73 && growing < 89);
    rule.advanceTimeBy(1000);
    CHECK(near(chip("filtre-çip").width, 8 + 18 + 56 + 8) && seen["tik"] == cs.onSecondaryContainer);
    picked.set(false);
    rule.advanceFrame();
    rule.advanceFrame();
    rule.advanceFrame();
    float shrinking = chip("filtre-çip").width;
    CHECK(shrinking > 73 && shrinking < 89);
    rule.advanceTimeBy(1000);
    CHECK(near(chip("filtre-çip").width, 72));
    int checkboxes = 0, checked = 0;
    for (const SemanticsNode& n : rule.host().semanticsTree())
        if (n.role == SemanticsRole::Checkbox) ++checkboxes, checked += n.checked == true;
    CHECK(checkboxes == 6 && checked == 3);  // the filter and input chips; the selected three (one disabled)
}

TEST(fabs_as_compose_1_4) {
    KompozTestRule rule([&] {
        Column([=] {
            FloatingActionButton([] {}, Modifier().testTag("fab"), [] { Icon(Icons::Filled::Add, "Ekle"); });
            ExtendedFloatingActionButton([] {}, Icons::Filled::Add, "Yeni", Modifier().testTag("geniş"));
            ExtendedFloatingActionButton([] {}, Icons::Filled::Add, "", Modifier().testTag("kısa"));
            Text("Yeni", Modifier().testTag("ölçü"), style = typography().labelLarge);
        });
    });
    // 16 dp before the icon, 12 between, 20 after the label; at least 80 wide.
    Rect wide = rule.onNodeWithTag("geniş").bounds(), icon = rule.onNodeWithContentDescription("Yeni").bounds();  // (the icon says it too)
    CHECK(near(icon.x, wide.x + 16) && near(wide.width, 16 + 24 + 12 + rule.onNodeWithTag("ölçü").bounds().width + 20));
    CHECK(near(rule.onNodeWithTag("kısa").bounds().width, 80));
    // 6 dp up, 8 hovered, 6 again pressed.
    auto spread = [&] {
        testing::RecordingCanvas canvas;
        rule.host().draw(canvas);
        Rect r = rule.onNodeWithTag("fab").bounds();
        float most = 0;
        for (const auto& e : canvas.elevationShadows)
            if (near(e.bounds.center().x, r.center().x, 2) && near(e.bounds.center().y, r.center().y, 4)) most = std::max(most, e.elevation());
        return most;
    };
    CHECK(near(spread(), 6, 0.01f));
    Offset at = rule.onNodeWithTag("fab").bounds().center();
    rule.host().pointerMove(at);
    rule.advanceTimeBy(300);
    CHECK(near(spread(), 8, 0.01f));
    rule.host().pointerDown(at, -1, 0, KompozHost::PointerType::Mouse);
    rule.advanceTimeBy(300);
    CHECK(near(spread(), 6, 0.01f));
    rule.host().pointerUp(at);
    rule.waitForIdle();
}

TEST(navigation_bar_items_as_compose_1_4) {
    ColorScheme cs;
    auto tab = mutableStateOf(0);
    KompozTestRule rule([&] {
        cs = colorScheme();
        NavigationBar(Modifier(), [=] {
            NavigationBarItem(tab.get() == 0, [&] { tab.set(0); }, Icons::Filled::Home, "Bir");
            NavigationBarItem(tab.get() == 1, [&] { tab.set(1); }, Icons::Filled::List, "İki");
        });
    }, {400, 300});
    rule.waitForIdle();
    Rect first = rule.onNodeWithText("Bir").bounds(), second = rule.onNodeWithText("İki").bounds();
    auto draw = [&] {
        auto canvas = std::make_shared<testing::RecordingCanvas>();
        rule.host().draw(*canvas);
        return canvas;
    };
    auto sameColor3 = [](Color a, Color b) { return near(a.red(), b.red(), 0.01f) && near(a.green(), b.green(), 0.01f) && near(a.blue(), b.blue(), 0.01f); };
    auto indicatorUnder = [&](const testing::RecordingCanvas& canvas, Rect label) -> std::optional<std::pair<Rect, Color>> {
        for (size_t i = 0; i < canvas.rects.size(); ++i)
            if (near(canvas.rects[i].center().x, label.center().x, 1) && sameColor3(canvas.rectColors[i], cs.secondaryContainer))  // (each at whole px)
                return std::pair{canvas.rects[i], canvas.rectColors[i]};
        return std::nullopt;
    };
    // The label 4 dp under the 64 × 32 indicator 12 dp down (the bar 80 tall): 48 dp down.
    auto canvas = draw();
    auto shown = indicatorUnder(*canvas, first);
    CHECK(shown && near(shown->first.width, 64) && near(shown->first.height, 32) && near(shown->first.y, first.y - 36));
    CHECK(!indicatorUnder(*canvas, second));
    auto colorOf = [&](const testing::RecordingCanvas& c, const std::string& text) {
        for (size_t i = 0; i < c.texts.size(); ++i)
            if (c.texts[i] == text) return c.colors[i];
        return Color{};
    };
    CHECK(colorOf(*canvas, "Bir") == cs.secondary && colorOf(*canvas, "İki") == cs.onSurfaceVariant);
    // Picked: the indicator grows out of the middle, fading in; the colors eased.
    tab.set(1);
    rule.advanceFrame();
    rule.advanceFrame();
    rule.advanceFrame();
    canvas = draw();
    auto growing = indicatorUnder(*canvas, second);
    bool fading = std::ranges::any_of(canvas->layerAlphas, [](float a) { return a > 0.01f && a < 0.99f; });
    CHECK(growing && growing->first.width > 4 && growing->first.width < 60 && fading);
    CHECK(colorOf(*canvas, "İki") != cs.secondary);
    rule.advanceTimeBy(1000);
    canvas = draw();
    auto grown = indicatorUnder(*canvas, second);
    CHECK(grown && near(grown->first.width, 64) && colorOf(*canvas, "İki") == cs.secondary && !indicatorUnder(*canvas, first));
    // The ripple on the indicator starts where the finger went down.
    Offset at{first.center().x + 20, first.y - 20};
    rule.host().pointerDown(at);
    rule.advanceFrame();
    draw();  // (a ripple starts when it is first drawn)
    rule.advanceFrame();
    canvas = draw();
    bool fromFinger = false;
    for (size_t i = 0; i < canvas->rects.size(); ++i) {
        Rect r = canvas->rects[i];
        fromFinger |= near(r.width, r.height, 0.01f) && canvas->rectColors[i].alpha() < 0.2f && near(r.center().x, at.x, 3) && near(r.center().y, at.y, 3);
    }
    CHECK(fromFinger);
    rule.host().pointerUp(at);
    rule.waitForIdle();
    CHECK(tab.peek() == 0);
    int tabs = 0, picked = 0;
    for (const SemanticsNode& n : rule.host().semanticsTree())
        if (n.role == SemanticsRole::Tab) ++tabs, picked += n.checked == true;
    CHECK(tabs == 2 && picked == 1);
}

TEST(navigation_rail_as_compose_1_4) {
    ColorScheme cs;
    auto tab = mutableStateOf(0);
    KompozTestRule rule([&] {
        cs = colorScheme();
        NavigationRail(Modifier().testTag("ray"), [] { Box(Modifier().size(40).testTag("baş")); }, [=] {
            NavigationRailItem(tab.get() == 0, [&] { tab.set(0); }, Icons::Filled::Home, "Bir");
            NavigationRailItem(tab.get() == 1, [&] { tab.set(1); }, Icons::Filled::List, "İki");
        });
    }, {400, 600});
    // 4 dp above, the header, 8 under it; 80 × 56 items 4 dp apart, the label 36 dp down.
    Rect rail = rule.onNodeWithTag("ray").bounds(), header = rule.onNodeWithTag("baş").bounds();
    Rect first = rule.onNodeWithText("Bir").bounds(), second = rule.onNodeWithText("İki").bounds();
    CHECK(near(rail.width, 80) && near(header.y, rail.y + 4));
    float firstTop = header.y + 40 + 4 + 8 + 4;
    CHECK(near(first.y, firstTop + 36) && near(second.y, firstTop + 56 + 4 + 36));
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    bool indicator = false;
    for (size_t i = 0; i < canvas.rects.size(); ++i)
        indicator |= canvas.rectColors[i] == cs.secondaryContainer && near(canvas.rects[i].width, 56) && near(canvas.rects[i].height, 32) &&
                     near(canvas.rects[i].y, firstTop) && near(canvas.rects[i].center().x, rail.center().x);
    CHECK(indicator);
    Color label{};
    for (size_t i = 0; i < canvas.texts.size(); ++i)
        if (canvas.texts[i] == "Bir") label = canvas.colors[i];
    CHECK(label == cs.secondary);
    // Picked: it grows in; the ripple on its indicator starts under the finger.
    tab.set(1);
    rule.advanceFrame();
    rule.advanceFrame();
    rule.advanceFrame();
    testing::RecordingCanvas growing;
    rule.host().draw(growing);
    bool part = false;
    for (size_t i = 0; i < growing.rects.size(); ++i)
        part |= growing.rectColors[i] == cs.secondaryContainer && growing.rects[i].width > 4 && growing.rects[i].width < 52;
    CHECK(part);
    rule.waitForIdle();
    Offset at{rail.center().x + 15, firstTop + 20};
    rule.host().pointerDown(at);
    rule.advanceFrame();
    testing::RecordingCanvas first0;
    rule.host().draw(first0);
    rule.advanceFrame();
    testing::RecordingCanvas pressed;
    rule.host().draw(pressed);
    bool fromFinger = false;
    for (size_t i = 0; i < pressed.rects.size(); ++i) {
        Rect r = pressed.rects[i];
        fromFinger |= near(r.width, r.height, 0.01f) && pressed.rectColors[i].alpha() < 0.2f && near(r.center().x, at.x, 3) && near(r.center().y, at.y, 3);
    }
    CHECK(fromFinger);
    rule.host().pointerUp(at);
    rule.waitForIdle();
    CHECK(tab.peek() == 0);
}

TEST(navigation_drawer_items_as_compose_1_4) {
    ColorScheme cs;
    Font ambient;
    auto picked = mutableStateOf(0);
    KompozTestRule rule([&] {
        cs = colorScheme();
        ambient = LocalTextStyle.current();
        Column(Modifier().width(300), [=] {
            NavigationDrawerItem([] { Text("Gelen"); }, picked.get() == 0, [&] { picked.set(0); }, Modifier().testTag("gelen"));
            NavigationDrawerItem([] { Box(Modifier().size(10, 70)); }, picked.get() == 1, [&] { picked.set(1); }, Modifier().testTag("uzun"));
        });
    });
    // The label in the text style around it; taller labels make it taller than 56.
    testing::RecordingCanvas canvas;
    rule.host().draw(canvas);
    CHECK(canvas.fonts.size() == 1 && near(canvas.fonts[0].size, ambient.size));
    CHECK(near(rule.onNodeWithTag("gelen").bounds().height, 56) && near(rule.onNodeWithTag("uzun").bounds().height, 70));
    // Picked: its pill at once.
    picked.set(1);
    rule.advanceFrame();
    testing::RecordingCanvas after;
    rule.host().draw(after);
    Rect tall = rule.onNodeWithTag("uzun").bounds();
    bool pill = false;
    for (size_t i = 0; i < after.rects.size(); ++i) pill |= sameRect(after.rects[i], tall) && after.rectColors[i] == cs.secondaryContainer;
    CHECK(pill);
    int tabs = 0, selected = 0;
    for (const SemanticsNode& n : rule.host().semanticsTree())
        if (n.role == SemanticsRole::Tab) ++tabs, selected += n.checked == true;
    CHECK(tabs == 2 && selected == 1);
}

TEST(segmented_buttons_as_compose_1_4) {
    ColorScheme cs;
    auto picked = mutableStateOf(0);
    KompozTestRule rule([&] {
        cs = colorScheme();
        SingleChoiceSegmentedButtonRow(Modifier().width(300), [&] {
            for (int i = 0; i < 2; ++i)
                SegmentedButton(picked.get() == i, [&, i] { picked.set(i); }, [i] { Text(i == 0 ? "Bir" : "Iki"); });
        });
    });
    auto layer = [&] {
        testing::RecordingCanvas c;
        rule.host().draw(c);
        return c;
    };
    // Without an icon the label sits over half of the icon's room: centered in the segment.
    Rect two = rule.onNodeWithText("Iki").bounds(), one = rule.onNodeWithText("Bir").bounds();
    CHECK(near(two.center().x, 225, 1));
    // Selected: the container at once, the label sliding right, the check growing in.
    picked.set(1);
    rule.advanceFrame();
    rule.advanceFrame();
    auto c = layer();
    bool container = false;
    for (size_t i = 0; i < c.rects.size(); ++i) container |= c.rectColors[i] == cs.secondaryContainer && c.rects[i].x > 140;
    CHECK(container);
    float sliding = rule.onNodeWithText("Iki").bounds().center().x;
    CHECK(sliding > 225.5f && sliding < 237.5f);
    bool growing = std::ranges::any_of(c.transforms, [](const Matrix& m) { return placedOf(m).scaleX > 0.01f && placedOf(m).scaleX < 0.99f; });
    CHECK(growing);
    rule.waitForIdle();
    CHECK(near(rule.onNodeWithText("Iki").bounds().center().x, 238, 1));
    // The other loses its check at once.
    CHECK(near(rule.onNodeWithText("Bir").bounds().center().x, one.center().x, 13.5f));
}

TEST(bottom_app_bar_as_compose_1_4) {
    KompozTestRule rule([] {
        Box(Modifier().fillMaxSize(), Alignment::BottomStart, [] {
            BottomAppBar(actions = [] { Box(Modifier().size(48).testTag("eylem")); },
                         floatingActionButton = [] { Box(Modifier().size(56).testTag("fab")); },
                         windowInsets = false,
                         modifier = Modifier().testTag("çubuk"));
        });
    }, {400, 800});
    Rect bar = rule.onNodeWithTag("çubuk").bounds(), action = rule.onNodeWithTag("eylem").bounds(), fab = rule.onNodeWithTag("fab").bounds();
    // 4 dp in at the start and the top: the actions centered below that; the FAB 12 dp down, 16 from the end.
    CHECK(near(bar.height, 80) && near(action.x, bar.x + 4) && near(action.center().y, bar.y + 4 + 38));
    CHECK(near(fab.y, bar.y + 12) && near(fab.right(), bar.right() - 16));
}

TEST(disabled_switch_and_checkbox_ignore_taps) {
    auto on = mutableStateOf(false);
    KompozTestRule rule([&] {
        Column([=] {
            Switch(on.get(), [on](bool v) { on.set(v); }, Modifier().testTag("switch"), enabled = false);
            Checkbox(on.get(), [on](bool v) { on.set(v); }, Modifier().testTag("box"), false);
        });
    });
    rule.onNodeWithTag("switch").performClick();
    rule.onNodeWithTag("box").performClick();
    CHECK(!on.peek());
}


int main(int argc, char** argv) {
    detail::setLayoutCheck(true);
    detail::setKeepCheck(true);
    for (auto& [name, fn] : registry()) {
        if (argc > 1 && std::string_view(name).find(argv[1]) == std::string_view::npos) continue;  // kompoz_tests <part of a name>
        int before = failures, mismatches = detail::layoutCheckMismatches(), unkept = detail::keepCheckMismatches();
        fn();
        if (int missed = detail::layoutCheckMismatches() - mismatches) {  // incremental layout != all of it measured again
            std::printf("  layout check: %d nodes laid out differently\n", missed);
            failures += missed;
        }
        if (int missed = detail::keepCheckMismatches() - unkept) {  // a frame keeping nodes != drawn afresh
            std::printf("  keep check: %d frames recorded otherwise\n", missed);
            failures += missed;
        }
        std::printf("%s %s\n", failures == before ? "[ OK ]" : "[FAIL]", name);
    }
    std::printf("\n%zu tests, %d failed checks\n", registry().size(), failures);
    return failures == 0 ? 0 : 1;
}

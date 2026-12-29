#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "doctest.h"
#include "gui/layout_generated.h"
#include "gui/views.h"
#include "ids.h"
#include "plugin.h"
#include "pluginterfaces/gui/iplugviewcontentscalesupport.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "public.sdk/source/vst/hosting/module.h"
#include "vstgui/lib/cbitmap.h"
#include "vstgui/lib/cframe.h"
#include "vstgui/lib/coffscreencontext.h"
#include "vstgui/lib/controls/ccontrol.h"
#include "vstgui/lib/events.h"
#include "vstgui/lib/platform/platformfactory.h"
#include "vstgui/plugin-bindings/vst3editor.h"

namespace vst = Steinberg::Vst;
namespace layout = rpb::gui::layout;
using rpb::ParamId;
using Steinberg::int32;
using Steinberg::IPlugView;
using Steinberg::IPtr;
using Steinberg::kResultOk;
using Steinberg::kResultTrue;
using Steinberg::owned;
using Steinberg::tresult;
using Steinberg::TUID;
using Steinberg::uint32;
using VSTGUI::CPoint;
using VSTGUI::CRect;

namespace {

vst::ParamID tag(ParamId id) { return static_cast<vst::ParamID>(id); }
double norm(ParamId id, double plain) { return rpb::plainToNormalized(id, plain); }

// ホストへの通知の記録。
struct Edit {
    char kind;  // b = 開始、p = 変更、e = 終了
    vst::ParamID id;
    double value;
};

struct Handler : vst::IComponentHandler {
    std::vector<Edit> edits;
    virtual ~Handler() = default;
    tresult PLUGIN_API beginEdit(vst::ParamID id) override {
        edits.push_back({'b', id, 0});
        return kResultOk;
    }
    tresult PLUGIN_API performEdit(vst::ParamID id, vst::ParamValue v) override {
        edits.push_back({'p', id, v});
        return kResultOk;
    }
    tresult PLUGIN_API endEdit(vst::ParamID id) override {
        edits.push_back({'e', id, 0});
        return kResultOk;
    }
    tresult PLUGIN_API restartComponent(int32) override { return kResultOk; }
    tresult PLUGIN_API queryInterface(const TUID, void**) override { return Steinberg::kNoInterface; }
    uint32 PLUGIN_API addRef() override { return 1; }
    uint32 PLUGIN_API release() override { return 1; }

    // 種類だけを並べた文字列。続く変更は 1 つにまとめる。id 以外の通知があれば ? を入れる。
    std::string kinds(ParamId id) const {
        std::string s;
        for (const Edit& e : edits) {
            if (e.id != tag(id)) s += '?';
            else if (e.kind != 'p' || s.empty() || s.back() != 'p') s += e.kind;
        }
        return s;
    }
};

// 見えない親の窓と、そこに開いた画面。
struct Window : Steinberg::IPlugFrame {
    HWND hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"", WS_POPUP, 0, 0,
                                600, 360, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    IPtr<IPlugView> view;

    explicit Window(IPlugView* v, double scale = 0) : view(owned(v)) {
        REQUIRE((hwnd != nullptr));
        REQUIRE(view);
        view->setFrame(this);
        if (scale > 0) setScale(scale);
        REQUIRE(view->attached(hwnd, Steinberg::kPlatformTypeHWND) == kResultTrue);
    }
    virtual ~Window() { close(); }
    void close() {
        if (!view) return;
        view->setFrame(nullptr);
        CHECK(view->removed() == kResultTrue);
        view = nullptr;
        DestroyWindow(hwnd);
    }
    void setScale(double scale) {
        Steinberg::FUnknownPtr<Steinberg::IPlugViewContentScaleSupport> support(view);
        REQUIRE(support);
        CHECK(support->setContentScaleFactor(static_cast<float>(scale)) == kResultTrue);
    }
    std::pair<int, int> size() const {
        Steinberg::ViewRect r;
        REQUIRE(view->getSize(&r) == kResultTrue);
        return {r.getWidth(), r.getHeight()};
    }
    VSTGUI::CFrame& frame() const {
        auto* editor = dynamic_cast<VSTGUI::VST3Editor*>(view.get());
        REQUIRE((editor != nullptr));
        REQUIRE((editor->getFrame() != nullptr));
        return *editor->getFrame();
    }

    tresult PLUGIN_API resizeView(IPlugView* v, Steinberg::ViewRect* r) override {
        SetWindowPos(hwnd, nullptr, 0, 0, r->getWidth(), r->getHeight(),
                     SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        return v->onSize(r);
    }
    tresult PLUGIN_API queryInterface(const TUID, void**) override { return Steinberg::kNoInterface; }
    uint32 PLUGIN_API addRef() override { return 1; }
    uint32 PLUGIN_API release() override { return 1; }
};

struct Synth {
    Handler handler;
    IPtr<rpb::Plugin> plugin = owned(new rpb::Plugin);
    Synth() {
        REQUIRE(plugin->initialize(nullptr) == kResultOk);
        plugin->setComponentHandler(&handler);
    }
    ~Synth() {
        plugin->setComponentHandler(nullptr);
        plugin->terminate();
        CHECK(plugin->addRef() == 2);  // 画面が参照を残していない
        plugin->release();
    }
    IPlugView* createView() { return plugin->createView(vst::ViewType::kEditor); }
    double get(ParamId id) { return plugin->getParamNormalized(tag(id)); }
    double plain(ParamId id) { return rpb::normalizedToPlain(id, get(id)); }
    void set(ParamId id, double normalized) { plugin->setParamNormalized(tag(id), normalized); }
};

VSTGUI::CControl& control(const Window& w, ParamId id) {
    VSTGUI::CControl* found = nullptr;
    auto* root = w.frame().getView(0)->asViewContainer();
    REQUIRE((root != nullptr));
    root->forEachChild([&](VSTGUI::CView* v) {
        auto* c = dynamic_cast<VSTGUI::CControl*>(v);
        if (c && c->getTag() == static_cast<int32>(tag(id))) {
            CHECK((found == nullptr));
            found = c;
        }
    });
    REQUIRE((found != nullptr));
    return *found;
}

// 絵の原本での位置(拡大前の座標)。
CPoint center(ParamId id) {
    const int p = static_cast<int>(id);
    const auto of = [](const auto& i) { return CPoint(i.x + i.w / 2, i.y + i.h / 2); };
    for (const auto& i : layout::kKnob) if (i.param == p) return of(i);
    for (const auto& i : layout::kSlide) if (i.param == p) return of(i);
    for (const auto& i : layout::kMenu) if (i.param == p) return of(i);
    for (const auto& i : layout::kPush) if (i.param == p) return of(i);
    FAIL("部品が無い");
    return {};
}

struct Mouse {
    VSTGUI::CFrame& frame;
    double scale = 1.0;
    VSTGUI::Modifiers modifiers{};

    template <class E>
    void send(E& e, CPoint at) {
        e.mousePosition = CPoint(at.x * scale, at.y * scale);
        e.modifiers = modifiers;
        frame.dispatchEvent(e);
    }
    bool down(CPoint at, uint32_t clicks = 1, VSTGUI::MouseButton b = VSTGUI::MouseButton::Left) {
        VSTGUI::MouseDownEvent e({}, b);
        e.clickCount = clicks;
        send(e, at);
        return e.consumed;
    }
    void move(CPoint at, VSTGUI::MouseButton b = VSTGUI::MouseButton::Left) {
        VSTGUI::MouseMoveEvent e({}, b);
        send(e, at);
    }
    void up(CPoint at) {
        VSTGUI::MouseUpEvent e({}, VSTGUI::MouseButton::Left);
        send(e, at);
    }
    void wheel(CPoint at, double delta) {
        VSTGUI::MouseWheelEvent e;
        e.deltaY = delta;
        send(e, at);
    }
};

// 溜まった遅延更新とタイマーを流す。
void pump(int ms) {
    const ULONGLONG until = GetTickCount64() + static_cast<ULONGLONG>(ms);
    do {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(5);
    } while (GetTickCount64() < until);
}

struct Picture {
    VSTGUI::SharedPointer<VSTGUI::CBitmap> bitmap;
    std::vector<uint32_t> pixels;
    int width = 0;

    uint32_t at(double x, double y, double scale = 1) const {
        const auto index = static_cast<std::size_t>(static_cast<int>(y * scale) * width +
                                                    static_cast<int>(x * scale));
        return pixels.at(index);
    }
    void save(const std::string& path) const {
        const auto png = VSTGUI::getPlatformFactory().createBitmapMemoryPNGRepresentation(
            bitmap->getPlatformBitmap());
        std::ofstream(path, std::ios::binary)
            .write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
    }
};

uint32_t rgb(layout::Color c) {
    return (static_cast<uint32_t>(c.r) << 16) | (static_cast<uint32_t>(c.g) << 8) | c.b;
}

Picture paint(CPoint size, const std::function<void(VSTGUI::CDrawContext&)>& draw) {
    Picture p;
    p.bitmap = VSTGUI::renderBitmapOffscreen(size, 1.0, draw);
    REQUIRE((p.bitmap != nullptr));
    auto access = VSTGUI::owned(VSTGUI::CBitmapPixelAccess::create(p.bitmap, false));
    REQUIRE((access != nullptr));
    p.width = static_cast<int>(access->getBitmapWidth());
    bool isOpaque = true;
    for (uint32_t y = 0; y < access->getBitmapHeight(); ++y) {
        for (uint32_t x = 0; x < access->getBitmapWidth(); ++x) {
            VSTGUI::CColor c;
            access->setPosition(x, y);
            access->getColor(c);
            isOpaque = isOpaque && c.alpha == 255;
            p.pixels.push_back(rgb({c.red, c.green, c.blue}));
        }
    }
    CHECK(isOpaque);  // 塗り残しが無い
    return p;
}

Picture screenshot(const Window& w) {
    VSTGUI::CFrame& frame = w.frame();
    const CRect all(CPoint(0, 0), frame.getViewSize().getSize());
    return paint(all.getSize(), [&](VSTGUI::CDrawContext& c) { frame.drawRect(&c, all); });
}

using State = std::map<ParamId, double>;

// 比較画像の 2 つ目の状態。mock.html の撮影と同じ値。
const State kMoved{{ParamId::IntervalMode, 1}, {ParamId::IntervalTime, 0.9},
                   {ParamId::IntervalSync, 3.0 / 7}, {ParamId::Order, 1},
                   {ParamId::FadeIn, 0.4}, {ParamId::FadeOut, 0.7},
                   {ParamId::BendRange, 1}, {ParamId::RealPitch, 1}, {ParamId::RealSpeaker, 1}};

}  // namespace

TEST_CASE("画面: 開くと原本の大きさで、9 個の部品がパラメータに結び付く") {
    Synth s;
    CHECK((s.plugin->createView("other") == nullptr));
    for (const auto& [id, value] : kMoved) s.set(id, value);
    Window w(s.createView());
    CHECK(w.size() == std::pair<int, int>(600, 360));
    for (const auto& [id, value] : kMoved) {
        CAPTURE(tag(id));
        CHECK(control(w, id).getValueNormalized() == doctest::Approx(value));
        CHECK(control(w, id).getDefaultValue() ==
              doctest::Approx(rpb::findParam(id)->stepCount ? rpb::findParam(id)->defaultPlain
                                                            : norm(id, rpb::findParam(id)->defaultPlain)));
    }
    pump(60);
    CHECK(s.handler.edits.empty());  // 開いただけでは何も書き込まない
}

TEST_CASE("画面: ホストが問い合わせた位置のパラメータを答える") {
    Synth s;
    Window w(s.createView());
    Steinberg::FUnknownPtr<vst::IParameterFinder> finder(w.view);
    REQUIRE(finder);
    for (const auto& [id, value] : kMoved) {
        const CPoint c = center(id);
        vst::ParamID found = 0;
        CHECK(finder->findParameter(static_cast<int32>(c.x), static_cast<int32>(c.y), found) == kResultTrue);
        CHECK(found == tag(id));
    }
    vst::ParamID found = 0;
    CHECK(finder->findParameter(5, 5, found) != kResultTrue);
}

TEST_CASE("つまみ: 縦ドラッグと Shift で変わり、開始・変更・終了が伝わる") {
    Synth s;
    Window w(s.createView());
    Mouse m{w.frame()};
    const CPoint c = center(ParamId::FadeIn);
    CHECK(m.down(c));
    CHECK(s.handler.kinds(ParamId::FadeIn) == "b");
    m.move(c - CPoint(0, 50));
    CHECK(s.get(ParamId::FadeIn) == doctest::Approx(0.25));
    m.modifiers.add(VSTGUI::ModifierKey::Shift);
    m.move(c - CPoint(0, 90));
    CHECK(s.get(ParamId::FadeIn) == doctest::Approx(0.27));
    m.move(c + CPoint(30, -80));  // 横の動きは関係ない
    CHECK(s.get(ParamId::FadeIn) == doctest::Approx(0.265));
    m.up(c);
    CHECK(s.handler.kinds(ParamId::FadeIn) == "bpe");
    CHECK(s.handler.edits[s.handler.edits.size() - 2].value == s.get(ParamId::FadeIn));
    m.move(c - CPoint(0, 200));  // 離した後は動かない
    CHECK(s.get(ParamId::FadeIn) == doctest::Approx(0.265));
}

TEST_CASE("つまみ: 範囲の端で止まり、ボタンの離れを見逃しても終わる") {
    Synth s;
    Window w(s.createView());
    Mouse m{w.frame()};
    const CPoint c = center(ParamId::FadeOut);
    m.down(c);
    m.move(c - CPoint(0, 1000));
    CHECK(s.get(ParamId::FadeOut) == 1.0);
    m.move(c - CPoint(0, 900));  // 行き過ぎた分は溜めない
    CHECK(s.get(ParamId::FadeOut) == doctest::Approx(0.5));
    m.move(c, VSTGUI::MouseButton::None);
    CHECK(s.get(ParamId::FadeOut) == doctest::Approx(0.5));
    CHECK(s.handler.kinds(ParamId::FadeOut) == "bpe");
}

TEST_CASE("つまみ: 段のあるものは段の値だけを送り、ゆっくり動かしても進む") {
    Synth s;
    Window w(s.createView());
    Mouse m{w.frame()};
    const CPoint c = center(ParamId::BendRange);
    m.down(c);
    for (int y = 1; y <= 25; ++y) m.move(c - CPoint(0, y));  // 25 / 200 = 3 段
    m.up(c);
    CHECK(s.plain(ParamId::BendRange) == 5.0);
    for (const Edit& e : s.handler.edits) {
        if (e.kind == 'p') CHECK(e.value * 24 == doctest::Approx(std::round(e.value * 24)).epsilon(1e-6));
    }
}

TEST_CASE("つまみ: ダブルクリックで初期値") {
    Synth s;
    Window w(s.createView());
    Mouse m{w.frame()};
    for (ParamId id : {ParamId::IntervalTime, ParamId::BendRange}) {
        s.set(id, 0.9);
        s.handler.edits.clear();
        CHECK(m.down(center(id), 2));
        m.up(center(id));
        CHECK(s.plain(id) == doctest::Approx(rpb::findParam(id)->defaultPlain));
        CHECK(s.handler.kinds(id) == "bpe");
    }
}

TEST_CASE("つまみ: ホイール 1 刻みと Shift、しばらくすると操作が終わる") {
    Synth s;
    Window w(s.createView());
    Mouse m{w.frame()};
    const CPoint c = center(ParamId::FadeIn);
    m.wheel(c, 1);
    m.wheel(c, 1);
    CHECK(s.get(ParamId::FadeIn) == doctest::Approx(0.04));
    m.modifiers.add(VSTGUI::ModifierKey::Shift);
    m.wheel(c, -1);
    CHECK(s.get(ParamId::FadeIn) == doctest::Approx(0.038));
    CHECK(s.handler.kinds(ParamId::FadeIn) == "bp");
    pump(700);
    CHECK(s.handler.kinds(ParamId::FadeIn) == "bpe");

    s.handler.edits.clear();
    for (int i = 0; i < 4; ++i) m.wheel(center(ParamId::BendRange), 0.5);  // 細かい刻みは溜める
    CHECK(s.plain(ParamId::BendRange) == 4.0);
    s.set(ParamId::BendRange, 0.5);  // 外から変わったら、そこから
    m.wheel(center(ParamId::BendRange), 1);
    CHECK(s.plain(ParamId::BendRange) == 13.0);
}

TEST_CASE("つまみ: ホイールの直後につかんでも、開始と終了が対になる") {
    Synth s;
    Window w(s.createView());
    Mouse m{w.frame()};
    const CPoint c = center(ParamId::FadeIn);
    m.wheel(c, 1);
    m.down(c);
    m.wheel(c, 1);  // ドラッグ中のホイールは無視
    CHECK(s.get(ParamId::FadeIn) == doctest::Approx(0.02));
    pump(600);
    m.move(c - CPoint(0, 20));
    m.up(c);
    CHECK(s.get(ParamId::FadeIn) == doctest::Approx(0.12));
    CHECK(s.handler.kinds(ParamId::FadeIn) == "bpebpe");
}

TEST_CASE("スイッチ: クリックで切り替わる") {
    Synth s;
    Window w(s.createView());
    Mouse m{w.frame()};
    for (ParamId id : {ParamId::IntervalMode, ParamId::Order, ParamId::RealPitch, ParamId::RealSpeaker}) {
        CAPTURE(tag(id));
        s.handler.edits.clear();
        CHECK(m.down(center(id)));
        m.up(center(id));
        CHECK(s.get(id) == 1.0);
        CHECK(s.handler.kinds(id) == "bpe");
        m.down(center(id), 2);  // 速い 2 回目も 1 回と数える
        m.up(center(id));
        CHECK(s.get(id) == 0.0);
    }
}

TEST_CASE("操作できるのは部品の上だけ") {
    Synth s;
    Window w(s.createView());
    Mouse m{w.frame()};
    for (const auto& i : layout::kKnob) CHECK_FALSE(m.down(CPoint(i.x + i.w / 2, i.y + i.h + 12)));
    for (const auto& i : layout::kPush) CHECK_FALSE(m.down(CPoint(i.x + i.w + 12, i.y + 12)));
    for (const auto& i : layout::kSlide) CHECK_FALSE(m.down(CPoint(i.x - 6, i.y + 12)));
#if !defined(VSTGUI_LIVE_EDITING)  // Debug では SDK の画面編集用のメニューが出る
    CHECK_FALSE(m.down(center(ParamId::RealPitch), 1, VSTGUI::MouseButton::Right));
#endif
    CHECK(s.handler.edits.empty());
}

TEST_CASE("Sync: 一覧は中核の表のとおりで、選ぶと伝わる") {
    Synth s;
    Window w(s.createView());
    auto* menu = dynamic_cast<rpb::gui::MenuView*>(&control(w, ParamId::IntervalSync));
    REQUIRE((menu != nullptr));
    const auto list = menu->createMenu();
    REQUIRE(list->getNbEntries() == 8);
    CHECK(list->getEntry(0)->getTitle().getString() == "1/32");
    CHECK(list->getEntry(7)->getTitle().getString() == "1/256T");
    CHECK(list->getCurrentIndex() == 2);
    menu->choose(-1);  // 選ばずに閉じた
    CHECK(s.handler.edits.empty());
    menu->choose(5);
    CHECK(s.plain(ParamId::IntervalSync) == 5.0);
    CHECK(s.handler.kinds(ParamId::IntervalSync) == "bpe");
}

TEST_CASE("Interval Mode: 使わない側が薄くなる。操作でもオートメーションでも、開き直しても") {
    Synth s;
    auto w = std::make_unique<Window>(s.createView());
    const auto& time = layout::kKnob[0];
    const auto& sync = layout::kMenu[0];
    const auto isTimeDim = [&] {
        return screenshot(*w).at(time.x + time.w / 2 - 6, time.y + time.h / 2) == rgb(layout::color::knobOff);
    };
    const auto isSyncDim = [&] { return screenshot(*w).at(sync.x + 3, sync.y + 3) == rgb(layout::color::knobOff); };
    CHECK_FALSE(isTimeDim());
    CHECK(isSyncDim());
    s.set(ParamId::IntervalMode, 1);  // ホストから
    CHECK(isTimeDim());
    CHECK_FALSE(isSyncDim());
    w = nullptr;
    w = std::make_unique<Window>(s.createView());
    CHECK(isTimeDim());
    CHECK_FALSE(isSyncDim());
    Mouse{w->frame()}.down(center(ParamId::IntervalMode));
    CHECK_FALSE(isTimeDim());
    CHECK(isSyncDim());
}

TEST_CASE("絵: 部品ごとに描いた結果が、切り取らずに全部描いたものと一致する") {
    Synth s;
    Window w(s.createView());
    for (const State& state : {State{}, kMoved, State{{ParamId::IntervalTime, 1}, {ParamId::FadeIn, 1}, {ParamId::FadeOut, 1}}}) {
        for (const auto& p : rpb::paramTable()) {
            const auto it = state.find(p.id);
            s.set(p.id, it != state.end() ? it->second : norm(p.id, p.defaultPlain));
        }
        const Picture actual = screenshot(w);
        const Picture expected = paint(CPoint(layout::kWidth, layout::kHeight), [&](VSTGUI::CDrawContext& c) {
            rpb::gui::drawAll(c, [&](ParamId id) { return s.get(id); });
        });
        REQUIRE(actual.pixels.size() == expected.pixels.size());
        std::size_t differences = 0;
        for (std::size_t i = 0; i < actual.pixels.size(); ++i) differences += actual.pixels[i] != expected.pixels[i];
#if !defined(VSTGUI_LIVE_EDITING)  // Debug では SDK の画面編集用のボタンが重なる
        CHECK(differences == 0);
#endif
    }
}

TEST_CASE("絵: 四捨五入の境目の値でも、DAW の表示と同じ数字を出す") {
    Synth s;
    Window w(s.createView());
    for (const auto& [id, plain] : {std::pair{ParamId::FadeIn, 12.25}, std::pair{ParamId::FadeIn, 0.05},
                                    std::pair{ParamId::IntervalTime, 5.25}}) {
        CAPTURE(tag(id));
        CAPTURE(plain);
        s.set(id, norm(id, plain));
        const Picture actual = screenshot(w);
        const Picture expected = paint(CPoint(layout::kWidth, layout::kHeight), [&](VSTGUI::CDrawContext& c) {
            rpb::gui::drawAll(c, [&](ParamId p) { return s.get(p); });
        });
#if !defined(VSTGUI_LIVE_EDITING)  // Debug では SDK の画面編集用のボタンが重なる
        CHECK((actual.pixels == expected.pixels));
#endif
    }
}

// 期待する絵を、画面の描画関数を使わずに直接描く。描画関数そのものの誤りも見つけるため。
TEST_CASE("絵: 操作の案内が下の帯に出る") {
    Synth s;
    Window w(s.createView());
    const Picture actual = screenshot(w);
    const auto convert = [](layout::Color c) { return VSTGUI::CColor(c.r, c.g, c.b); };
    const Picture expected = paint(CPoint(600, 360), [&](VSTGUI::CDrawContext& c) {
        c.setDrawMode(VSTGUI::kAntiAliasing | VSTGUI::kNonIntegralMode);
        c.setFillColor(convert(layout::color::lower));
        c.drawRect(CRect(0, 0, 600, 360), VSTGUI::kDrawFilled);
        c.setFillColor(convert(layout::color::bodyShade));  // 画面の下端の線
        c.drawRect(CRect(0, 358, 600, 360), VSTGUI::kDrawFilled);
        const char* text = "Drag / Wheel: adjust     Shift: fine     Double-click: reset     Right-click: type a value";
        c.setFontColor(convert(layout::color::print));
        c.setFont(VSTGUI::makeOwned<VSTGUI::CFontDesc>("Tahoma", 11, VSTGUI::kNormalFace));
        c.drawString(text, CPoint(300 - c.getStringWidth(text) / 2, 352 - .5));
    });
    int wrong = 0, inked = 0;
    for (int y = 336; y < 360; ++y) {  // 下のパネルの下端から、画面の下端まで
        for (int x = 0; x < 600; ++x) {
            wrong += actual.at(x, y) != expected.at(x, y);
            inked += y < 358 && expected.at(x, y) != rgb(layout::color::lower);
        }
    }
#if !defined(VSTGUI_LIVE_EDITING)  // Debug では SDK の画面編集用のボタンが重なる
    CHECK(wrong == 0);
#endif
    CHECK(inked > 50);  // 期待する絵にも文字が出ている
}

TEST_CASE("絵: 色は生成物のとおり") {
    Synth s;
    Window w(s.createView());
    const Picture p = screenshot(w);
    CHECK(p.at(300, 60) == rgb(layout::color::body));
    CHECK(p.at(12, 350) == rgb(layout::color::lower));
    CHECK(p.at(layout::kPanel[0].x + 5, layout::kPanel[0].y + 5) == rgb(layout::color::panel));
    CHECK(p.at(center(ParamId::RealPitch).x, center(ParamId::RealPitch).y) == rgb(layout::color::button));
}

TEST_CASE("表示倍率: 開く前でも後でも、大きさ・絵・操作の位置が追従する") {
    Synth s;
    for (double scale : {1.25, 1.5, 2.0}) {
        CAPTURE(scale);
        const std::pair<int, int> size(static_cast<int>(600 * scale), static_cast<int>(360 * scale));
        s.set(ParamId::RealPitch, 0);
        {
            Steinberg::IPtr<IPlugView> view = owned(s.createView());
            Steinberg::FUnknownPtr<Steinberg::IPlugViewContentScaleSupport> support(view);
            support->setContentScaleFactor(static_cast<float>(scale));
            Steinberg::ViewRect r;
            view->getSize(&r);
            CHECK(std::pair<int, int>(r.getWidth(), r.getHeight()) == size);  // 窓を作る前に尋ねるホスト
        }
        Window before(s.createView(), scale);
        Window after(s.createView());
        after.setScale(scale);
        for (Window* w : {&before, &after}) {
            CHECK(w->size() == size);
            const Picture p = screenshot(*w);
            CHECK(p.width == size.first);
            CHECK(p.at(595, 355, scale) == rgb(layout::color::lower));
            Mouse{w->frame(), scale}.down(center(ParamId::RealPitch));
        }
        CHECK(s.get(ParamId::RealPitch) == 0.0);
        after.setScale(1.0);
        CHECK(after.size() == std::pair<int, int>(600, 360));
    }
}

TEST_CASE("複数: 2 つの画面と 2 つのインスタンスが混ざらない") {
    Synth a, b;
    Window a1(a.createView()), a2(a.createView()), b1(b.createView());
    Mouse{a1.frame()}.down(center(ParamId::Order));
    CHECK(control(a2, ParamId::Order).getValueNormalized() == 1.0f);
    CHECK(control(b1, ParamId::Order).getValueNormalized() == 0.0f);
    CHECK(b.get(ParamId::Order) == 0.0);
    CHECK(b.handler.edits.empty());
    a1.close();
    a.set(ParamId::Order, 0);
    CHECK(control(a2, ParamId::Order).getValueNormalized() == 0.0f);
}

TEST_CASE("開閉: 操作の途中で閉じても、操作の終わりが伝わる") {
    Synth s;
    {
        Window w(s.createView());
        Mouse m{w.frame()};
        m.down(center(ParamId::FadeIn));
        m.move(center(ParamId::FadeIn) - CPoint(0, 20));
    }
    CHECK(s.handler.kinds(ParamId::FadeIn) == "bpe");
    s.handler.edits.clear();
    {
        Window w(s.createView());
        Mouse{w.frame()}.wheel(center(ParamId::FadeIn), 1);
    }
    CHECK(s.handler.kinds(ParamId::FadeIn) == "bpe");
    pump(600);  // 閉じた後にタイマーが動いても何も起きない
    CHECK(s.handler.kinds(ParamId::FadeIn) == "bpe");
}

TEST_CASE("開閉: 何度も開閉しても、窓や描画の資源が増えない") {
    Synth s;
    const auto cycle = [&] {
        Window w(s.createView());
        s.set(ParamId::IntervalMode, s.get(ParamId::IntervalMode) > 0.5 ? 0 : 1);
        screenshot(w);
        pump(0);
    };
    const auto resources = [](DWORD kind) { return GetGuiResources(GetCurrentProcess(), kind); };
    for (int i = 0; i < 5; ++i) cycle();
    const DWORD gdi = resources(GR_GDIOBJECTS), user = resources(GR_USEROBJECTS);
#ifdef _DEBUG
    _CrtMemState before, after;
    _CrtMemCheckpoint(&before);
#endif
    for (int i = 0; i < 50; ++i) cycle();
#ifdef _DEBUG
    _CrtMemCheckpoint(&after);
    // 作業用の領域が数個増えて頭打ちになる(300 回で 6 個)。開閉ごとの漏れなら 50 個以上になる。
    CHECK(after.lCounts[_NORMAL_BLOCK] < before.lCounts[_NORMAL_BLOCK] + 50);
#endif
    CHECK(resources(GR_GDIOBJECTS) <= gdi);
    CHECK(resources(GR_USEROBJECTS) <= user);
}

// できあがったバンドルを、ホストと同じ手順で読み込む。
TEST_CASE("バンドル: Contents/Resources の uidesc で画面が開き、何度開閉しても落ちない") {
    std::string error;
    const auto module = VST3::Hosting::Module::create(RPB_BUNDLE, error);
    REQUIRE_MESSAGE(module, error);
    const auto uid = VST3::UID::fromTUID(rpb::kPluginUid.toTUID());
    vst::HostApplication host;
    std::vector<IPtr<vst::IComponent>> components;
    for (int i = 0; i < 2; ++i) {
        components.push_back(module->getFactory().createInstance<vst::IComponent>(uid));
        REQUIRE(components.back());
        REQUIRE(components.back()->initialize(&host) == kResultOk);
    }
    for (int i = 0; i < 20; ++i) {
        std::vector<std::unique_ptr<Window>> windows;
        for (const auto& c : components) {
            Steinberg::FUnknownPtr<vst::IEditController> controller(c);
            REQUIRE(controller);
            windows.push_back(std::make_unique<Window>(controller->createView(vst::ViewType::kEditor), i % 2 ? 1.5 : 0));
            CHECK(windows.back()->size().first == (i % 2 ? 900 : 600));
            CHECK((GetWindow(windows.back()->hwnd, GW_CHILD) != nullptr));
        }
        pump(0);
    }
    for (const auto& c : components) c->terminate();
    components.clear();
}

// RPB_GUI_SHOTS にフォルダーを渡したときだけ、mock と比べるための PNG を書く。
TEST_CASE("PNG: 撮影") {
    char* folder = nullptr;
    std::size_t length = 0;
    _dupenv_s(&folder, &length, "RPB_GUI_SHOTS");
    const std::unique_ptr<char, decltype(&std::free)> guard(folder, &std::free);
    if (!folder) return;
    Synth s;
    Window w(s.createView(), 2.0);
    screenshot(w).save(std::string(folder) + "/plugin-def.png");
    for (const auto& [id, value] : kMoved) s.set(id, value);
    screenshot(w).save(std::string(folder) + "/plugin-sync.png");
    w.setScale(1.0);
    screenshot(w).save(std::string(folder) + "/plugin-sync-1x.png");
}

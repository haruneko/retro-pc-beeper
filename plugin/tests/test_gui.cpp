#define NOMINMAX
#include <windows.h>
#include <imm.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <iterator>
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
#include "pluginterfaces/vst/ivstcontextmenu.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "public.sdk/source/vst/hosting/module.h"
#include "vstgui/lib/cbitmap.h"
#include "vstgui/lib/cframe.h"
#include "vstgui/lib/coffscreencontext.h"
#include "vstgui/lib/controls/ccontrol.h"
#include "vstgui/lib/controls/ctextedit.h"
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

struct Handler : vst::IComponentHandler, vst::IComponentHandler3 {
    std::vector<Edit> edits;
    int menus = 0;  // ホストのメニューを求められた回数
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
    vst::IContextMenu* PLUGIN_API createContextMenu(IPlugView*, const vst::ParamID*) override {
        ++menus;
        return nullptr;
    }
    tresult PLUGIN_API queryInterface(const TUID iid, void** obj) override {
        QUERY_INTERFACE(iid, obj, vst::IComponentHandler3::iid, vst::IComponentHandler3)
        *obj = nullptr;
        return Steinberg::kNoInterface;
    }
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
    static constexpr int kFar = -30000;  // 表示しても見えない所
    bool isLate = false;  // resizeView を受けるだけで、窓は後から変えるホストの真似
    HWND hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"", WS_POPUP, kFar, kFar,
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
    // VSTGUI の窓。OS からのメッセージはここに来る。
    HWND child() const { return GetWindow(hwnd, GW_CHILD); }
    // 描き直しの印は、表示している窓にしか付かない。
    void show() {
        ShowWindow(hwnd, SW_SHOWNOACTIVATE);
        UpdateWindow(child());
        REQUIRE(IsWindowVisible(child()));
    }
    void resize(int width, int height) {
        SetWindowPos(hwnd, nullptr, 0, 0, width, height, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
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
        if (isLate) return kResultTrue;
        resize(r->getWidth(), r->getHeight());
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

// OS が持つ、左右のボタンの状態を作る。
void setButtons(bool isLeftDown, bool isRightDown) {
    // OS が本物の状態を後から書き戻すことがあるので、読んで合うまで書き直す。
    for (int i = 0; i < 100; ++i) {
        BYTE keys[256];
        GetKeyboardState(keys);
        keys[VK_LBUTTON] = isLeftDown ? 0x80 : 0;
        keys[VK_RBUTTON] = isRightDown ? 0x80 : 0;
        SetKeyboardState(keys);
        if ((GetKeyState(VK_LBUTTON) < 0) == isLeftDown && (GetKeyState(VK_RBUTTON) < 0) == isRightDown) return;
    }
    FAIL("ボタンの状態を作れない");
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
        setButtons(false, false);  // 画面は、左が離れたかを OS に聞く。人が本物の左を押していても離れたことにする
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

// 決まった時間ではなく、起きるまで待つ(混んだ機械では、タイマーが遅れる)。
bool isCapturedSoon(HWND window) {
    for (const ULONGLONG until = GetTickCount64() + 5000; GetCapture() != window && GetTickCount64() < until;) pump(0);
    return GetCapture() == window;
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

namespace {

// 窓に、描き直しの印が付いている範囲。
CRect dirtyArea(const Window& w) {
    RECT r{};
    GetUpdateRect(w.child(), &r, FALSE);
    return CRect(r.left, r.top, r.right, r.bottom);
}
bool isAllDirty(const Window& w) {
    return dirtyArea(w) == CRect(CPoint(0, 0), CPoint(w.size().first, w.size().second));
}

// 描かずにタイマーだけを進め、全体の描き直しが求められた回数を数える。enough 回になるか、時間が来たら返す。
int countRedraws(const Window& w, int ms, int enough) {
    int count = 0;
    const ULONGLONG until = GetTickCount64() + static_cast<ULONGLONG>(ms);
    do {
        MSG msg;
        while (count < enough && PeekMessageW(&msg, nullptr, WM_TIMER, WM_TIMER, PM_REMOVE)) {
            DispatchMessageW(&msg);
            if (isAllDirty(w)) ++count;
            ValidateRect(w.child(), nullptr);
        }
        Sleep(2);
    } while (count < enough && GetTickCount64() < until);
    return count;
}
// 起きるまで待ち(混んだ機械ではタイマーが遅れる)、その後しばらく見て、2 回目が無いことを確かめる。
bool isRedrawnOnceLater(const Window& w) {
    return countRedraws(w, 5000, 1) == 1 && countRedraws(w, 400, 1) == 0;
}

std::size_t differences(const Picture& a, const Picture& b) {
    REQUIRE(a.pixels.size() == b.pixels.size());
    std::size_t n = 0;
    for (std::size_t i = 0; i < a.pixels.size(); ++i) n += a.pixels[i] != b.pixels[i];
    return n;
}

}  // namespace

TEST_CASE("描き直し: 倍率を変えた直後に、新しい大きさの全体を描き直す") {
    Synth s;
    Window w(s.createView()), fresh(s.createView(), 1.5);
    w.show();
    REQUIRE(dirtyArea(w).isEmpty());
    w.setScale(1.5);
    CHECK(isAllDirty(w));
    UpdateWindow(w.child());
    CHECK(dirtyArea(w).isEmpty());
    CHECK(differences(screenshot(w), screenshot(fresh)) == 0);
}

TEST_CASE("描き直し: ホストが後から窓を変えて onSize を呼んだ時も、全体を描き直す") {
    Synth s;
    Window w(s.createView()), fresh(s.createView(), 1.5);
    w.show();
    w.isLate = true;
    w.setScale(1.5);
    CHECK((dirtyArea(w) == CRect(0, 0, 600, 360)));  // 親の窓からはみ出した分には、まだ印が付かない
    w.resize(900, 540);
    ValidateRect(w.child(), nullptr);  // 窓を広げただけでは描き直しが起きない場合
    Steinberg::ViewRect r(0, 0, 900, 540);
    CHECK(w.view->onSize(&r) == kResultTrue);
    CHECK(isAllDirty(w));
    ValidateRect(w.child(), nullptr);
    CHECK(isRedrawnOnceLater(w));
    CHECK(differences(screenshot(w), screenshot(fresh)) == 0);
}

TEST_CASE("描き直し: 印を消されても、少し後にもう一度だけ描き直す") {
    Synth s;
    Window w(s.createView());
    w.show();
    w.setScale(1.5);
    w.setScale(1.25);  // 続けて変わっても、後からの描き直しは最後の変更の 1 回
    ValidateRect(w.child(), nullptr);
    CHECK(isRedrawnOnceLater(w));

    w.setScale(1.5);
    w.close();  // 待っている間に閉じても落ちない
    pump(200);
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

namespace {

// VSTGUI は、キーボードの本物の Shift を見る。テスト中に人が押していたら、離すまで待つ。
void waitForShiftRelease() {
    for (int i = 0; i < 1000 && GetAsyncKeyState(VK_SHIFT) < 0; ++i) Sleep(5);
}

// OS からのマウスのメッセージ。どのボタンが押されているかも、OS と同じように持つ。
struct RawMouse {
    HWND hwnd;
    double scale = 1.0;
    WPARAM held = 0;

    ~RawMouse() {
        held = 0;
        sync();
    }
    void sync() const { setButtons((held & MK_LBUTTON) != 0, (held & MK_RBUTTON) != 0); }
    void send(UINT message, CPoint at) const {
        sync();
        SendMessageW(hwnd, message, held, MAKELPARAM(static_cast<int>(at.x * scale), static_cast<int>(at.y * scale)));
    }
    void move(CPoint at) const { send(WM_MOUSEMOVE, at); }
    // MK_XBUTTON1 と 2 は、親指で押す、戻る / 進むのボタン。
    void press(WPARAM button, CPoint at) {
        held |= button;
        if (isSide(button)) return sendSide(WM_XBUTTONDOWN, button, at);
        send(button == MK_LBUTTON ? WM_LBUTTONDOWN : button == MK_RBUTTON ? WM_RBUTTONDOWN : WM_MBUTTONDOWN, at);
    }
    void release(WPARAM button, CPoint at) {
        held &= ~button;
        if (isSide(button)) return sendSide(WM_XBUTTONUP, button, at);
        send(button == MK_LBUTTON ? WM_LBUTTONUP : button == MK_RBUTTON ? WM_RBUTTONUP : WM_MBUTTONUP, at);
    }
    static bool isSide(WPARAM button) { return button == MK_XBUTTON1 || button == MK_XBUTTON2; }
    void sendSide(UINT message, WPARAM button, CPoint at) const {
        sync();
        SendMessageW(hwnd, message, MAKEWPARAM(held, button == MK_XBUTTON1 ? XBUTTON1 : XBUTTON2),
                     MAKELPARAM(static_cast<int>(at.x * scale), static_cast<int>(at.y * scale)));
    }
    void wheel(UINT message, int amount, CPoint at) const {
        POINT p{static_cast<int>(at.x * scale), static_cast<int>(at.y * scale)};
        ClientToScreen(hwnd, &p);
        waitForShiftRelease();
        SendMessageW(hwnd, message, MAKEWPARAM(held, amount), MAKELPARAM(p.x, p.y));
    }
};

struct Entry {
    Window& w;
    double scale = 1.0;
    RawMouse mouse{w.child(), scale};

    HWND edit() const { return FindWindowExW(w.child(), nullptr, L"EDIT", nullptr); }
    int count() const {
        int n = 0;
        for (HWND h = nullptr; (h = FindWindowExW(w.child(), h, L"EDIT", nullptr)) != nullptr;) ++n;
        return n;
    }
    // OS の入力欄も、その下の部品も残っていない。
    bool isClosed() const {
        bool isVisible = false;
        w.frame().getView(0)->asViewContainer()->forEachChild([&](VSTGUI::CView* v) {
            if (dynamic_cast<VSTGUI::CTextEdit*>(v)) isVisible = isVisible || v->isVisible();
        });
        return !edit() && !isVisible;
    }
    void click(WPARAM button, CPoint at) {
        mouse.press(button, at);
        mouse.release(button, at);
    }
    void open(ParamId id) {
        click(MK_RBUTTON, center(id));
        REQUIRE((edit() != nullptr));
    }
    std::wstring text() const {
        wchar_t s[256] = {};
        GetWindowTextW(edit(), s, 256);
        return s;
    }
    void type(const wchar_t* s) const { SendMessageW(edit(), WM_SETTEXT, 0, reinterpret_cast<LPARAM>(s)); }
    // 押したキーは、フォーカスのある窓に届く。文字への変換も OS に任せる。
    static void key(WPARAM k) {
        waitForShiftRelease();
        PostMessageW(GetFocus(), WM_KEYDOWN, k, 1);
        pump(20);
    }
};

std::wstring wide(const std::string& s) { return {s.begin(), s.end()}; }  // ASCII だけ

void setPlain(Synth& s, ParamId id, double plain) { s.set(id, norm(id, plain)); }

// その部品の通知だけを並べた文字列。続く変更もまとめない。
std::string editsOf(const Synth& s, ParamId id) {
    std::string kinds;
    for (const Edit& e : s.handler.edits) if (e.id == tag(id)) kinds += e.kind;
    return kinds;
}

const CPoint kNowhere(300, 60);  // 部品の無い所
const ParamId kSwitches[] = {ParamId::IntervalMode, ParamId::Order, ParamId::RealPitch, ParamId::RealSpeaker};

}  // namespace

TEST_CASE("入力欄: 絵・名前・値のどこを右クリックしても、値の位置に開き、単位なしの値が全部選ばれている") {
    Synth s;
    setPlain(s, ParamId::FadeIn, 12.5);
    Window w(s.createView());
    Entry e{w};
    const std::map<ParamId, std::wstring> texts{{ParamId::IntervalTime, L"20.0"}, {ParamId::FadeIn, L"12.5"},
                                                {ParamId::FadeOut, L"0.0"}, {ParamId::BendRange, L"2"}};
    REQUIRE(std::size(layout::kEntryRect) == texts.size());
    for (const auto& i : layout::kEntryRect) {
        CAPTURE(i.param);
        const auto id = static_cast<ParamId>(i.param);
        const double x = i.x + i.w / 2;
        for (const CPoint& at : {center(id), CPoint(x, i.y - 8), CPoint(x, i.y + i.h - 2)}) {
            e.click(MK_RBUTTON, at);
            REQUIRE((e.edit() != nullptr));
            CHECK(e.count() == 1);
            CHECK((GetFocus() == e.edit()));
            CHECK((e.text() == texts.at(id)));
            DWORD from = 1, to = 0;
            SendMessageW(e.edit(), EM_GETSEL, reinterpret_cast<WPARAM>(&from), reinterpret_cast<LPARAM>(&to));
            CHECK(from == 0);
            CHECK(to == e.text().size());
        }
    }
    Entry::key(VK_ESCAPE);
    CHECK(e.isClosed());
    CHECK(s.handler.menus == 0);  // つまみの上では、ホストのメニューを求めない
    CHECK(s.handler.edits.empty());
}

#if !defined(VSTGUI_LIVE_EDITING)  // Debug では SDK の画面編集用のメニューが開き、閉じるまで戻らない
TEST_CASE("入力欄: スイッチ、Sync の選択、部品の無い所の右クリックでは開かず、今までどおりホストに任せる") {
    Synth s;
    Window w(s.createView());
    Entry e{w};
    std::vector<CPoint> places{center(ParamId::IntervalSync), kNowhere, CPoint(320, 150), CPoint(300, 352)};
    for (ParamId id : kSwitches) places.push_back(center(id));
    for (const CPoint& at : places) {
        CAPTURE(at.x);
        CAPTURE(at.y);
        s.handler.menus = 0;
        e.click(MK_RBUTTON, at);
        CHECK(e.isClosed());
        CHECK(s.handler.menus == 1);
    }
    CHECK(s.handler.edits.empty());
    for (ParamId id : kSwitches) CHECK(s.get(id) == 0.0);
}
#endif

TEST_CASE("入力欄: 薄く表示中の Time でも開いて入り、Interval Mode は変わらない") {
    Synth s;
    s.set(ParamId::IntervalMode, 1);
    Window w(s.createView());
    Entry e{w};
    e.open(ParamId::IntervalTime);
    e.type(L"35");
    Entry::key(VK_RETURN);
    CHECK(e.isClosed());
    CHECK(s.plain(ParamId::IntervalTime) == doctest::Approx(35.0));
    CHECK(s.get(ParamId::IntervalMode) == 1.0);
    CHECK(s.handler.kinds(ParamId::IntervalTime) == "bpe");
}

TEST_CASE("入力欄: 文字と背景の色は、原本の slotText と slot") {
    Synth s;
    s.set(ParamId::IntervalMode, 1);  // 薄い Time でも同じ色
    Window w(s.createView());
    Entry e{w};
    for (const auto& i : layout::kEntryRect) {
        CAPTURE(i.param);
        e.open(static_cast<ParamId>(i.param));
        // OS の入力欄は、描く前にこのメッセージで色を尋ねる
        const HDC dc = CreateCompatibleDC(nullptr);
        const auto brush = reinterpret_cast<HBRUSH>(SendMessageW(w.child(), WM_CTLCOLOREDIT, reinterpret_cast<WPARAM>(dc),
                                                                 reinterpret_cast<LPARAM>(e.edit())));
        const COLORREF text = GetTextColor(dc), back = GetBkColor(dc);
        DeleteDC(dc);
        LOGBRUSH fill{};
        GetObjectW(brush, sizeof fill, &fill);
        const auto color = [](layout::Color c) { return RGB(c.r, c.g, c.b); };
        CHECK(text == color(layout::color::slotText));
        CHECK(back == color(layout::color::slot));
        CHECK(fill.lbColor == color(layout::color::slot));  // 文字の無い所
    }
}

TEST_CASE("入力欄: 倍率を変えても、位置と文字の大きさが値の表示に合う") {
    Synth s;
    for (double scale : {1.0, 1.5, 2.0}) {
        CAPTURE(scale);
        Window before(s.createView(), scale), after(s.createView());
        after.setScale(scale);
        for (Window* w : {&before, &after}) {
            Entry e{*w, scale};
            for (const auto& i : layout::kEntryRect) {
                CAPTURE(i.param);
                e.open(static_cast<ParamId>(i.param));
                RECT r;
                GetWindowRect(e.edit(), &r);
                MapWindowPoints(nullptr, w->child(), reinterpret_cast<POINT*>(&r), 2);
                CHECK(std::abs(r.left - i.x * scale) <= 1);
                CHECK(std::abs(r.right - (i.x + i.w) * scale) <= 1);
                CHECK(r.top >= i.y * scale - 1);  // 上下は、文字の高さに合わせて少し縮む
                CHECK(r.bottom <= (i.y + i.h) * scale + 1);
                CHECK(std::abs((r.top + r.bottom) / 2.0 - (i.y + i.h / 2) * scale) <= 1);
                LOGFONTW font{};
                GetObjectW(reinterpret_cast<HFONT>(SendMessageW(e.edit(), WM_GETFONT, 0, 0)), sizeof font, &font);
                CHECK(std::abs(std::abs(font.lfHeight) - layout::kEntryTextSize * scale) <= 1);
                CHECK(font.lfWeight == FW_BOLD);
                CHECK((std::wstring(font.lfFaceName) == wide(layout::kFont)));
            }
            Entry::key(VK_ESCAPE);
        }
    }
}

TEST_CASE("入力欄: Enter は確定、Esc は取り消し。閉じたらキーは親の窓に届き、次の欄も開いて閉じられる") {
    Synth s;
    Window w(s.createView());
    Entry e{w};
    for (int i = 0; i < 2; ++i) {
        setPlain(s, ParamId::FadeIn, 3);
        s.handler.edits.clear();
        e.open(ParamId::FadeIn);
        e.type(L"12.5");
        CHECK(s.handler.edits.empty());  // 打っている間は伝えない
        Entry::key(VK_RETURN);
        CHECK(e.isClosed());
        CHECK(s.plain(ParamId::FadeIn) == doctest::Approx(12.5));
        CHECK(s.handler.kinds(ParamId::FadeIn) == "bpe");
        REQUIRE(s.handler.edits.size() == 3);
        CHECK(s.handler.edits[1].value == s.get(ParamId::FadeIn));
        CHECK(control(w, ParamId::FadeIn).getValueNormalized() == doctest::Approx(s.get(ParamId::FadeIn)));
        CHECK((GetFocus() == w.hwnd));

        s.handler.edits.clear();
        e.open(ParamId::FadeIn);
        e.type(L"30");
        Entry::key(VK_ESCAPE);
        CHECK(e.isClosed());
        CHECK(s.plain(ParamId::FadeIn) == doctest::Approx(12.5));
        CHECK(s.handler.edits.empty());
        CHECK((GetFocus() == w.hwnd));
    }
}

TEST_CASE("入力欄: 画面の中のどこをどのボタンで押しても、確定してから普通の扱いになる") {
    Synth s;
    Window w(s.createView());
    Entry e{w};
    const CPoint same = center(ParamId::FadeIn), other = center(ParamId::BendRange), push = center(ParamId::RealPitch);
    for (WPARAM button : {MK_LBUTTON, MK_RBUTTON, MK_MBUTTON}) {
        for (const CPoint& at : {kNowhere, push, other, same}) {
            CAPTURE(button);
            CAPTURE(at.x);
            const bool isRight = button == MK_RBUTTON, isOnKnob = at == other || at == same;
#if defined(VSTGUI_LIVE_EDITING)
            if (isRight && !isOnKnob) continue;
#endif
            setPlain(s, ParamId::FadeIn, 3);
            const double pitch = s.get(ParamId::RealPitch);
            e.open(ParamId::FadeIn);
            e.type(L"12.5");
            s.handler.edits.clear();
            s.handler.menus = 0;
            e.mouse.press(button, at);
            CHECK(s.plain(ParamId::FadeIn) == doctest::Approx(12.5));
            CHECK(editsOf(s, ParamId::FadeIn) == (button == MK_LBUTTON && at == same ? "bpeb" : "bpe"));
            CHECK(s.handler.menus == (isRight && !isOnKnob ? 1 : 0));
            CHECK((GetCapture() == w.child()) == (button == MK_LBUTTON && isOnKnob));
            if (isRight && isOnKnob) {
                CHECK(e.count() == 1);
                CHECK((e.text() == (at == other ? L"2" : L"12.5")));
                CHECK((GetFocus() == e.edit()));
            } else {
                CHECK(e.isClosed());
                CHECK((GetFocus() == w.hwnd));
            }
            e.mouse.release(button, at);
            if (isRight && isOnKnob) {
                CHECK(e.count() == 1);  // ボタンを離しても閉じない
                Entry::key(VK_RETURN);
            }
            CHECK(e.isClosed());
            CHECK((GetFocus() == w.hwnd));
            CHECK(s.plain(ParamId::FadeIn) == doctest::Approx(12.5));
            CHECK(editsOf(s, ParamId::FadeIn) == (button == MK_LBUTTON && at == same ? "bpebe" : "bpe"));
            CHECK((s.get(ParamId::RealPitch) != pitch) == (button == MK_LBUTTON && at == push));
        }
    }
}

TEST_CASE("入力欄: スイッチを左で押すと、確定してから 1 回だけ切り替わる") {
    Synth s;
    Window w(s.createView());
    Entry e{w};
    for (ParamId id : kSwitches) {
        CAPTURE(tag(id));
        s.handler.edits.clear();
        e.click(MK_LBUTTON, center(id));
        const std::string plainClick = editsOf(s, id);  // 欄が開いていない時の 1 回ぶんの通知
        s.set(id, 0);
        setPlain(s, ParamId::IntervalTime, 20);
        e.open(ParamId::IntervalTime);
        e.type(L"50");
        s.handler.edits.clear();
        e.click(MK_LBUTTON, center(id));
        pump(20);
        CHECK(e.isClosed());
        CHECK(s.plain(ParamId::IntervalTime) == doctest::Approx(50.0));
        CHECK(s.get(id) == 1.0);
        CHECK(editsOf(s, ParamId::IntervalTime) == "bpe");
        CHECK(editsOf(s, id) == plainClick);
        REQUIRE(s.handler.edits.size() == 3 + plainClick.size());
        CHECK(s.handler.edits[2].id == tag(ParamId::IntervalTime));  // 先に欄の 3 つ、その後にスイッチ
        CHECK((GetFocus() == w.hwnd));
    }
}

TEST_CASE("入力欄: 打った直後に同じつまみを掴むと打った値が残り、そこから動く。フォーカスを戻してもドラッグが続く") {
    Synth s;
    Window w(s.createView());
    Entry e{w};
    const CPoint c = center(ParamId::FadeOut);
    e.open(ParamId::FadeOut);
    e.type(L"20");
    e.click(MK_LBUTTON, c);
    CHECK(s.plain(ParamId::FadeOut) == doctest::Approx(20.0));
    CHECK(s.handler.kinds(ParamId::FadeOut) == "bpebe");
    s.handler.edits.clear();
    e.open(ParamId::FadeOut);
    e.type(L"30");
    e.mouse.press(MK_LBUTTON, c);
    CHECK((GetFocus() == w.hwnd));
    pump(30);
    e.mouse.move(c - CPoint(0, 20));
    e.mouse.move(c - CPoint(0, 40));
    CHECK(s.plain(ParamId::FadeOut) == doctest::Approx(70.0));  // 1 px で 1 ms
    e.mouse.release(MK_LBUTTON, c);
    CHECK(s.handler.kinds(ParamId::FadeOut) == "bpebpe");
}

// 0.1.1 では、ほかのボタンを押すとドラッグが終わり、このテストもそれを確かめていた。
// 0.2.0 で要求を変え(左を離すまで続く)、期待する動きを直した。
TEST_CASE("掴んでいる間: 左以外のボタンを押して離しても、欄もメニューも開かず、左を離すまでドラッグが続く") {
    Synth s;
    Window w(s.createView());
    Entry e{w};
    const CPoint c = center(ParamId::FadeIn);
    for (WPARAM button : {MK_RBUTTON, MK_MBUTTON, MK_XBUTTON1, MK_XBUTTON2}) {
        for (const CPoint& at : {c - CPoint(0, 10), center(ParamId::BendRange), center(ParamId::RealPitch), kNowhere}) {
            CAPTURE(button);
            CAPTURE(at.x);
            s.set(ParamId::FadeIn, 0);
            s.handler.edits.clear();
            e.mouse.press(MK_LBUTTON, c);
            CHECK((GetCapture() == w.child()));
            e.mouse.move(c - CPoint(0, 10));
            CHECK(s.plain(ParamId::FadeIn) == doctest::Approx(10.0));  // 1 px で 1 ms
            e.mouse.press(button, at);
            CHECK(e.isClosed());
            CHECK(s.handler.kinds(ParamId::FadeIn) == "bp");
            e.mouse.move(c - CPoint(0, 20));
            CHECK(s.plain(ParamId::FadeIn) == doctest::Approx(20.0));
            e.mouse.release(button, at);
            CHECK(s.handler.kinds(ParamId::FadeIn) == "bp");
            CHECK(isCapturedSoon(w.child()));  // 窓の外へ出ても動きが届く
            e.mouse.move(c - CPoint(0, 30));
            CHECK(s.plain(ParamId::FadeIn) == doctest::Approx(30.0));
            e.mouse.release(MK_LBUTTON, c - CPoint(0, 30));
            CHECK((GetCapture() == nullptr));
            CHECK(e.isClosed());
            CHECK(s.handler.menus == 0);
            CHECK(s.handler.kinds(ParamId::FadeIn) == "bpe");
            e.mouse.move(c - CPoint(0, 60));  // 離した後は動かない
            CHECK(s.plain(ParamId::FadeIn) == doctest::Approx(30.0));
            CHECK(s.handler.kinds(ParamId::FadeIn) == "bpe");
        }
    }
    for (ParamId id : kSwitches) CHECK(s.get(id) == 0.0);
    e.open(ParamId::FadeIn);  // 終わった後は開く
}

TEST_CASE("掴んでいる間: ほかのボタンを押したまま左を離したら、そこで終わる") {
    Synth s;
    Window w(s.createView());
    Entry e{w};
    const CPoint c = center(ParamId::FadeIn);
    for (WPARAM button : {MK_RBUTTON, MK_MBUTTON, MK_XBUTTON1}) {
        CAPTURE(button);
        s.set(ParamId::FadeIn, 0);
        s.handler.edits.clear();
        e.mouse.press(MK_LBUTTON, c);
        e.mouse.move(c - CPoint(0, 20));
        e.mouse.press(button, c - CPoint(0, 20));
        e.mouse.release(MK_LBUTTON, c - CPoint(0, 20));
        CHECK(s.handler.kinds(ParamId::FadeIn) == "bpe");
        CHECK((GetCapture() == nullptr));
        e.mouse.move(c - CPoint(0, 60));
        e.mouse.release(button, c);
        CHECK(e.isClosed());
        CHECK(s.handler.menus == 0);
        CHECK(s.plain(ParamId::FadeIn) == doctest::Approx(20.0));
        CHECK(s.handler.kinds(ParamId::FadeIn) == "bpe");
    }
}

TEST_CASE("掴んでいる間: 左の離れを見逃しても、次に左を押した所で前のドラッグが終わる") {
    Synth s;
    Window w(s.createView());
    Mouse m{w.frame()};
    const CPoint c = center(ParamId::FadeIn);
    m.down(c);
    m.move(c - CPoint(0, 20));
    m.down(c);
    CHECK(s.handler.kinds(ParamId::FadeIn) == "bpeb");
    m.move(c - CPoint(0, 20));
    m.up(c);
    CHECK(s.plain(ParamId::FadeIn) == doctest::Approx(40.0));
    CHECK(s.handler.kinds(ParamId::FadeIn) == "bpebpe");
}

TEST_CASE("掴んでいる間: ほかのボタンを離した直後に画面を閉じても、終わりが 1 回伝わり、落ちない") {
    Synth s;
    {
        Window w(s.createView());
        RawMouse m{w.child()};
        const CPoint c = center(ParamId::FadeIn);
        m.press(MK_LBUTTON, c);
        m.move(c - CPoint(0, 20));
        m.press(MK_RBUTTON, c);
        m.release(MK_RBUTTON, c);
        w.close();
    }
    CHECK(s.handler.kinds(ParamId::FadeIn) == "bpe");
    pump(100);
    CHECK((GetCapture() == nullptr));
}

TEST_CASE("カーソル: つまみは上下、スイッチと Sync は手。掴んでいる間は、ほかの部品の上でも変わらない") {
    Synth s;
    Window w(s.createView());
    Mouse m{w.frame()};
    // VSTGUI は窓のクラスのカーソルを変える
    const auto is = [&](LPCWSTR name) {
        return reinterpret_cast<HCURSOR>(GetClassLongPtrW(w.child(), GCLP_HCURSOR)) == LoadCursorW(nullptr, name);
    };
    const CPoint knob = center(ParamId::FadeIn);
    m.move(knob, VSTGUI::MouseButton::None);
    CHECK(is(IDC_SIZENS));
    for (const CPoint& at : {center(ParamId::RealPitch), center(ParamId::IntervalSync), center(ParamId::IntervalMode)}) {
        m.move(at, VSTGUI::MouseButton::None);
        CHECK(is(IDC_HAND));
        m.move(knob, VSTGUI::MouseButton::None);
        m.down(knob);
        m.move(at);
        CHECK(is(IDC_SIZENS));
        m.move(kNowhere);
        CHECK(is(IDC_SIZENS));
        m.move(at);
        m.up(at);
        m.move(at, VSTGUI::MouseButton::None);
        CHECK(is(IDC_HAND));
    }
    m.move(kNowhere, VSTGUI::MouseButton::None);
    CHECK(is(IDC_ARROW));
}

TEST_CASE("入力欄: ほかの窓へ移ると確定する。フォーカスは移した先に残り、行き来しても勝手に開かない") {
    Synth s;
    Window w(s.createView()), other(s.createView());
    Entry e{w};
    for (HWND to : {other.hwnd, w.hwnd}) {  // 別の窓と、同じ DAW の画面
        s.set(ParamId::FadeIn, 0);
        s.handler.edits.clear();
        e.open(ParamId::FadeIn);
        e.type(L"6");
        SetFocus(to);
        CHECK(e.isClosed());
        CHECK(s.plain(ParamId::FadeIn) == doctest::Approx(6.0));
        CHECK(s.handler.kinds(ParamId::FadeIn) == "bpe");
        CHECK((GetFocus() == to));
        for (HWND h : {w.child(), other.hwnd, w.hwnd, w.child(), to}) {
            SetFocus(h);
            pump(10);
            CHECK(e.isClosed());
        }
        CHECK(s.handler.kinds(ParamId::FadeIn) == "bpe");
    }
    e.open(ParamId::FadeIn);
    Entry::key(VK_RETURN);
    CHECK(e.isClosed());
}

TEST_CASE("入力欄: 画面を閉じると確定する") {
    Synth s;
    {
        Window w(s.createView());
        Entry e{w};
        e.open(ParamId::BendRange);
        e.type(L"12");
    }
    CHECK(s.plain(ParamId::BendRange) == 12.0);
    CHECK(s.handler.kinds(ParamId::BendRange) == "bpe");
}

TEST_CASE("入力欄: 倍率が変わると確定し、キーは親の窓へ戻る。続けて開いた欄も Enter で閉じる") {
    Synth s;
    Window w(s.createView());
    {
        Entry e{w};
        e.open(ParamId::FadeIn);
        e.type(L"8");
        w.setScale(1.5);
        CHECK(e.isClosed());
        CHECK(s.plain(ParamId::FadeIn) == doctest::Approx(8.0));
        CHECK(s.handler.kinds(ParamId::FadeIn) == "bpe");
        CHECK((GetFocus() == w.hwnd));
    }
    Entry e{w, 1.5};
    e.open(ParamId::FadeIn);
    e.type(L"9");
    Entry::key(VK_RETURN);
    CHECK(e.isClosed());
    CHECK(s.plain(ParamId::FadeIn) == doctest::Approx(9.0));
    CHECK((GetFocus() == w.hwnd));
    // 欄が開いていなければ、フォーカスに触らない
    Window other(s.createView());
    SetFocus(other.hwnd);
    w.setScale(1.0);
    CHECK((GetFocus() == other.hwnd));
}

TEST_CASE("入力欄: Tab では何も起きない。変換が処理したキーでも閉じない") {
    Synth s;
    Window w(s.createView());
    Entry e{w};
    e.open(ParamId::FadeIn);
    e.type(L"8");
    for (WPARAM k : {VK_TAB, VK_PROCESSKEY}) {
        Entry::key(k);
        REQUIRE((e.edit() != nullptr));
        CHECK((GetFocus() == e.edit()));
        CHECK((e.text() == L"8"));
    }
    CHECK(s.handler.edits.empty());
    Entry::key(VK_RETURN);
    CHECK(s.plain(ParamId::FadeIn) == doctest::Approx(8.0));
}

TEST_CASE("入力欄: 日本語入力の変換中に閉じても、打った数字が入る") {
    Synth s;
    Window w(s.createView()), other(s.createView());
    Entry e{w};
    e.open(ParamId::FadeIn);
    wchar_t composing[] = L"３０";
    bool isComposing = false;
    if (HIMC context = ImmGetContext(e.edit())) {
        ImmSetOpenStatus(context, TRUE);
        ImmSetCompositionStringW(context, SCS_SETSTR, composing, 2 * sizeof(wchar_t), nullptr, 0);
        pump(50);  // 変換中になるのは、メッセージが回った後
        isComposing = ImmGetCompositionStringW(context, GCS_COMPSTR, nullptr, 0) > 0;
        ImmReleaseContext(e.edit(), context);
    }
    if (!isComposing) {
        MESSAGE("日本語入力が無いので、確かめていない");
        return;
    }
    CHECK(s.handler.edits.empty());
    SUBCASE("部品の無い所を押す") { e.click(MK_LBUTTON, kNowhere); }
    SUBCASE("別のつまみを右クリック") {
        e.click(MK_RBUTTON, center(ParamId::BendRange));
        CHECK((e.text() == L"2"));
        Entry::key(VK_ESCAPE);
    }
    SUBCASE("ほかの窓へ移る") { SetFocus(other.hwnd); }
    SUBCASE("倍率が変わる") { w.setScale(1.5); }
    SUBCASE("画面を閉じる") { w.close(); }
    CHECK(s.plain(ParamId::FadeIn) == doctest::Approx(30.0));
    CHECK(s.handler.kinds(ParamId::FadeIn) == "bpe");
    if (w.view) CHECK(e.isClosed());
}

TEST_CASE("入力欄: 文字が開いた時のままなら、確定しても何もしない。外から変わった値も残る") {
    Synth s;
    Window w(s.createView()), other(s.createView());
    Entry e{w};
    const std::function<void()> ways[] = {
        [] { Entry::key(VK_RETURN); },
        [&] { e.click(MK_LBUTTON, kNowhere); },
        [&] { SetFocus(other.hwnd); },
        [&] { w.setScale(1.0); },
    };
    for (const auto& close : ways) {
        setPlain(s, ParamId::FadeIn, 12.34);
        const double before = s.get(ParamId::FadeIn);
        e.open(ParamId::FadeIn);
        CHECK((e.text() == L"12.3"));
        close();
        CHECK(e.isClosed());
        CHECK(s.get(ParamId::FadeIn) == before);

        e.open(ParamId::FadeIn);
        setPlain(s, ParamId::FadeIn, 40);
        pump(60);
        CHECK((e.text() == L"12.3"));
        close();
        CHECK(e.isClosed());
        CHECK(s.plain(ParamId::FadeIn) == doctest::Approx(40.0));
    }
    CHECK(s.handler.edits.empty());
}

TEST_CASE("入力欄: 開いている間に値が変わっても、打ち直せば打った値になる") {
    Synth s;
    Window w(s.createView());
    Entry e{w};
    e.open(ParamId::FadeIn);
    e.type(L"7");
    setPlain(s, ParamId::FadeIn, 40);
    pump(60);
    CHECK((e.text() == L"7"));
    Entry::key(VK_RETURN);
    CHECK(s.plain(ParamId::FadeIn) == doctest::Approx(7.0));
}

TEST_CASE("入力欄: 開いている間は、どこで回してもホイールが効かず、欄も開いたまま") {
    Synth s;
    Window w(s.createView());
    Entry e{w};
    e.open(ParamId::BendRange);
    for (const auto& i : layout::kKnob) {
        e.mouse.wheel(WM_MOUSEWHEEL, 120, center(static_cast<ParamId>(i.param)));
        e.mouse.wheel(WM_MOUSEHWHEEL, 60, center(static_cast<ParamId>(i.param)));
    }
    const RawMouse{e.edit()}.wheel(WM_MOUSEWHEEL, 120, CPoint(5, 5));  // 欄そのものの上
    CHECK((e.edit() != nullptr));
    CHECK(s.handler.edits.empty());
    Entry::key(VK_ESCAPE);
    e.mouse.wheel(WM_MOUSEWHEEL, 60, center(ParamId::BendRange));
    e.mouse.wheel(WM_MOUSEWHEEL, 60, center(ParamId::BendRange));
    CHECK(s.plain(ParamId::BendRange) == 3.0);  // 閉じれば効く。開いている間の分は溜まっていない
}

TEST_CASE("入力欄: ホイールの直後に開いても、開始と終了が対になる") {
    Synth s;
    Window w(s.createView());
    Entry e{w};
    e.mouse.wheel(WM_MOUSEWHEEL, 120, center(ParamId::FadeIn));
    e.open(ParamId::FadeIn);
    CHECK(s.handler.kinds(ParamId::FadeIn) == "bpe");
    e.type(L"9");
    Entry::key(VK_RETURN);
    pump(600);
    CHECK(s.handler.kinds(ParamId::FadeIn) == "bpebpe");
    CHECK(s.plain(ParamId::FadeIn) == doctest::Approx(9.0));
}

TEST_CASE("入力欄: 打った文字の読み方。範囲外は端、読めない文字と空は何もしない") {
    Synth s;
    Window w(s.createView());
    Entry e{w};
    const struct {
        ParamId id;
        const wchar_t* text;
        double plain;
    } readable[] = {
        {ParamId::IntervalTime, L" 1 2.5 MS ", 12.5},
        {ParamId::IntervalTime, L"\uFF11\uFF12\uFF0E\uFF15\uFF4D\uFF53", 12.5},  // 12.5ms(全角)
        {ParamId::IntervalTime, L"0", 1},
        {ParamId::IntervalTime, L"999", 200},
        {ParamId::FadeIn, L"12.34", 12.34},
        {ParamId::FadeIn, L"\u30FC\uFF13", 0},  // ー3(全角)
        {ParamId::FadeOut, L"250ms", 200},
        {ParamId::BendRange, L"\u00B17 st", 7},
        {ParamId::BendRange, L"2.5", 3},
        {ParamId::BendRange, L"2.4", 2},
        {ParamId::BendRange, L"99", 24},
        {ParamId::BendRange, L"-4", 0},
    };
    for (const auto& c : readable) {
        CAPTURE(tag(c.id));
        CAPTURE(c.plain);
        setPlain(s, c.id, 5);
        s.handler.edits.clear();
        e.open(c.id);
        e.type(c.text);
        Entry::key(VK_RETURN);
        CHECK(e.isClosed());
        CHECK(s.plain(c.id) == doctest::Approx(c.plain));
        CHECK(s.handler.kinds(c.id) == "bpe");
    }
    s.handler.edits.clear();
    // 最後の 1 つは、対になっていないサロゲート
    for (const wchar_t* text : {L"", L" ", L"abc", L"1e1", L"1,5", L"--3", L"\xD800"}) {
        for (const auto& i : layout::kEntryRect) {
            const auto id = static_cast<ParamId>(i.param);
            const double before = s.get(id);
            e.open(id);
            e.type(text);
            Entry::key(VK_RETURN);
            CHECK(e.isClosed());
            CHECK(s.get(id) == before);
        }
    }
    e.open(ParamId::IntervalTime);  // 違う単位
    e.type(L"20 st");
    Entry::key(VK_RETURN);
    CHECK(s.handler.edits.empty());
}

TEST_CASE("入力欄: 1 文字ずつ打つと、選ばれていた値が置き換わる。スペースも欄に入り、親の窓には届かない") {
    Synth s;
    Window w(s.createView());
    Entry e{w};
    e.open(ParamId::FadeIn);
    for (int k : {int('1'), VK_SPACE, int('5')}) Entry::key(k);
    CHECK((e.text() == L"1 5"));
    CHECK((GetFocus() == e.edit()));
    // 矢印、Home、End、消すキーは、OS の入力欄の標準の動き
    for (int k : {VK_HOME, VK_RIGHT, VK_DELETE, VK_END, int('2'), VK_LEFT, VK_DECIMAL}) Entry::key(k);
    CHECK((e.text() == L"15.2"));
    Entry::key(VK_RETURN);
    CHECK(s.plain(ParamId::FadeIn) == doctest::Approx(15.2));
}

namespace {

// 出た OS のメニューを見て、すぐ閉じる。メニューの持ち主の窓に差し込む。
struct MenuWatch {
    static inline WNDPROC original = nullptr;
    static inline std::function<void(HMENU)> onMenu;
    HWND hwnd;

    MenuWatch(HWND h, std::function<void(HMENU)> f) : hwnd(h) {
        onMenu = std::move(f);
        original = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(h, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&proc)));
    }
    ~MenuWatch() { SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(original)); }
    static LRESULT CALLBACK proc(HWND h, UINT message, WPARAM wp, LPARAM lp) {
        if (message == WM_ENTERIDLE && wp == MSGF_MENU) {
            onMenu(reinterpret_cast<HMENU>(SendMessageW(reinterpret_cast<HWND>(lp), MN_GETHMENU, 0, 0)));
            return 0;
        }
        return CallWindowProcW(original, h, message, wp, lp);
    }
};

}  // namespace

TEST_CASE("入力欄: 欄の中の右クリックでは、OS のメニューが出て、欄は開いたまま") {
    Synth s;
    Window w(s.createView());
    Entry e{w};
    e.open(ParamId::FadeIn);
    e.type(L"8");
    HWND edit = e.edit();
    bool hasCopyAndPaste = false;
    {
        MenuWatch watch(edit, [&](HMENU menu) {
            const auto has = [&](UINT id) { return GetMenuState(menu, id, MF_BYCOMMAND) != UINT(-1); };
            hasCopyAndPaste = has(WM_COPY) && has(WM_PASTE);
            EndMenu();
        });
        SendMessageW(edit, WM_RBUTTONDOWN, MK_RBUTTON, MAKELPARAM(5, 5));
        SendMessageW(edit, WM_RBUTTONUP, 0, MAKELPARAM(5, 5));
    }
    CHECK(hasCopyAndPaste);
    CHECK((e.edit() == edit));
    CHECK(s.handler.menus == 0);
    CHECK(s.handler.edits.empty());
    Entry::key(VK_RETURN);
    CHECK(s.plain(ParamId::FadeIn) == doctest::Approx(8.0));
}

TEST_CASE("入力欄: 開いたまま画面を閉じることを繰り返しても、窓や描画の資源が増えない") {
    Synth s;
    const auto cycle = [&] {
        Window w(s.createView());
        Entry e{w};
        e.open(ParamId::FadeIn);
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
    CHECK(after.lCounts[_NORMAL_BLOCK] < before.lCounts[_NORMAL_BLOCK] + 50);
#endif
    CHECK(resources(GR_GDIOBJECTS) <= gdi);
    CHECK(resources(GR_USEROBJECTS) <= user);
}

TEST_CASE("入力欄: 開いたまま Sync の選択を左で押すと、確定してから一覧が出る。閉じた後のキーは親の窓に届く") {
    Synth s;
    Window w(s.createView());
    Entry e{w};
    e.open(ParamId::IntervalTime);
    e.type(L"50");
    int menus = 0, items = 0;
    double timeAtMenu = 0;
    bool wasClosedAtMenu = false;
    {
        MenuWatch watch(w.child(), [&](HMENU menu) {
            ++menus;
            items = GetMenuItemCount(menu);
            timeAtMenu = s.plain(ParamId::IntervalTime);
            wasClosedAtMenu = e.isClosed();
            EndMenu();
        });
        e.click(MK_LBUTTON, center(ParamId::IntervalSync));
        pump(20);
    }
    CHECK(menus == 1);
    CHECK(items == 8);
    CHECK(timeAtMenu == doctest::Approx(50.0));
    CHECK(wasClosedAtMenu);
    CHECK(s.handler.kinds(ParamId::IntervalTime) == "bpe");
    CHECK((GetFocus() == w.hwnd));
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

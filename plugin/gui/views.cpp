#include "gui/views.h"

#include <algorithm>
#include <cmath>
#include <iterator>

#include "vstgui/lib/cframe.h"
#include "vstgui/lib/events.h"

using namespace VSTGUI;

namespace rpb::gui {

namespace color = layout::color;

namespace {

constexpr double kPi = 3.14159265358979323846;

enum class Align { Left, Center, Right };

ParamId idOf(int param) { return static_cast<ParamId>(param); }

std::string valueText(ParamId id, double normalized) {
    return plainToText(id, normalizedToPlain(id, normalized));
}

// mock.html の描画命令と同じ名前と引数の並び。
class Canvas {
public:
    explicit Canvas(CDrawContext& context) : c(context) { c.setDrawMode(kAntiAliasing | kNonIntegralMode); }

    void rect(double x, double y, double w, double h, layout::Color col) {
        c.setFillColor(convert(col));
        c.drawRect(CRect(CPoint(x, y), CPoint(w, h)), kDrawFilled);
    }
    void line(double x1, double y1, double x2, double y2, layout::Color col, double t) {
        // drawLine は奇数の太さのとき半画素ずらすので、同じ形の四角形を塗る。
        const double length = std::hypot(x2 - x1, y2 - y1);
        const double nx = -(y2 - y1) / length * t / 2, ny = (x2 - x1) / length * t / 2;
        c.setFillColor(convert(col));
        c.drawPolygon({{x1 + nx, y1 + ny}, {x2 + nx, y2 + ny}, {x2 - nx, y2 - ny}, {x1 - nx, y1 - ny}},
                      kDrawFilled);
    }
    void disc(double x, double y, double r, layout::Color col) {
        c.setFillColor(convert(col));
        c.drawEllipse(CRect(x - r, y - r, x + r, y + r), kDrawFilled);
    }
    double text(const std::string& s, double x, double y, double size, layout::Color col,
                Align align = Align::Left, bool isBold = false) {
        c.setFont(makeOwned<CFontDesc>(layout::kFont, size, isBold ? kBoldFace : kNormalFace));
        c.setFontColor(convert(col));
        const double w = c.getStringWidth(s.c_str());
        if (align == Align::Center) x -= w / 2;
        if (align == Align::Right) x -= w;
        c.drawString(s.c_str(), CPoint(x, y - .5));  // VSTGUI の Direct2D 側が 0.5 足すのを打ち消す
        return w;
    }

private:
    static CColor convert(layout::Color col) { return CColor(col.r, col.g, col.b); }

    CDrawContext& c;
};

}  // namespace

bool isDimmed(ParamId id, IntervalMode mode) noexcept {
    return (id == ParamId::IntervalTime && mode == IntervalMode::Sync) ||
           (id == ParamId::IntervalSync && mode == IntervalMode::Time);
}

void drawBody(CDrawContext& context) {
    using namespace layout;
    Canvas c(context);
    c.rect(0, 0, kWidth, kHeight, color::body);
    c.rect(0, kLowerY, kWidth, kHeight - kLowerY, color::lower);
    c.rect(0, kLowerY - 1, kWidth, 1, color::bodyShade);
    c.rect(0, kLowerY, kWidth, 1, color::bodyLight);
    c.rect(0, 0, kWidth, 2, color::bodyLight);
    c.rect(0, kHeight - 2, kWidth, 2, color::bodyShade);
}

void drawTitle(CDrawContext& context, const layout::Title& i) {
    Canvas c(context);
    const double w = c.text(i.solid, i.x, i.y, i.size, color::print, Align::Left, true);
    const double w2 = c.text(i.striped, i.x + w, i.y, i.size, color::print, Align::Left, true);
    // 後半の文字は、本体の色の横線を重ねて縞にする。
    for (double y = i.y - i.size + 3; y < i.y + 7; y += 3) c.rect(i.x + w, y, w2 + 1, 1, color::body);
}

void drawLouver(CDrawContext& context, const layout::Louver& i) {
    Canvas c(context);
    for (int n = 0; n < i.lines; ++n) {
        c.rect(i.x, i.y + n * i.pitch, i.w, 2, color::groove);
        c.rect(i.x, i.y + n * i.pitch + 2, i.w, 1, color::bodyLight);
    }
}

void drawPanel(CDrawContext& context, const layout::Panel& i) {
    Canvas c(context);
    c.rect(i.x, i.y, i.w, i.h, color::panel);
    c.rect(i.x, i.y, i.w, 1, color::bodyShade);
    c.rect(i.x, i.y, 1, i.h, color::bodyShade);
    c.rect(i.x, i.y + i.h - 1, i.w, 1, color::bodyLight);
    c.rect(i.x + i.w - 1, i.y, 1, i.h, color::bodyLight);
    c.text(i.label, i.x + 10, i.y + 18, 12, color::print, Align::Left, true);
}

void drawKnob(CDrawContext& context, const layout::Knob& i, const PartState& state) {
    Canvas c(context);
    const bool dim = state.isDim;
    const double x = i.x + i.w / 2, y = i.y + i.h / 2, r = i.w / 2 - 8;
    const layout::Color ink = dim ? color::faded : color::print;
    const auto at = [](double v) { return kPi * (.75 + 1.5 * v); };
    for (int n = 0; n <= 10; ++n) {
        const double a = at(n / 10.0), dx = std::cos(a), dy = std::sin(a);
        c.line(x + dx * (r + 3), y + dy * (r + 3), x + dx * (r + 8), y + dy * (r + 8), ink, 1);
    }
    c.disc(x, y, r, dim ? color::knobOffEdge : color::knobEdge);
    c.disc(x, y, r - 4, dim ? color::knobOff : color::knob);
    const double a = at(state.normalized), dx = std::cos(a), dy = std::sin(a);
    c.line(x + dx * r * .3, y + dy * r * .3, x + dx * (r - 1), y + dy * (r - 1),
           dim ? color::faded : color::pointer, 3);
    c.text(i.label, x, i.y + i.h + 15, 12, ink, Align::Center);
    c.text(valueText(idOf(i.param), state.normalized), x, i.y + i.h + 30, 12, ink, Align::Center, true);
}

void drawSlide(CDrawContext& context, const layout::Slide& i, const PartState& state) {
    Canvas c(context);
    const bool on = state.normalized >= .5;
    const double half = i.w / 2, x = i.x + (on ? half : 0);
    c.rect(i.x, i.y, i.w, i.h, color::slot);
    c.rect(x + 2, i.y + 2, half - 4, i.h - 4, color::bodyLight);
    for (int n = -1; n <= 1; ++n) c.rect(x + half / 2 + n * 4, i.y + 6, 1, i.h - 12, color::bodyShade);
    if (!i.left) return;
    c.text(i.left, i.x - 12, i.y + 17, 12, on ? color::printSoft : color::print, Align::Right, !on);
    c.text(i.right, i.x + i.w + 12, i.y + 17, 12, on ? color::print : color::printSoft, Align::Left, on);
}

void drawMenu(CDrawContext& context, const layout::Menu& i, const PartState& state) {
    Canvas c(context);
    const bool dim = state.isDim;
    const layout::Color ink = dim ? color::faded : color::slotText;
    const double x = i.x + i.w - 14, y = i.y + 14;
    c.rect(i.x, i.y, i.w, i.h, dim ? color::knobOff : color::slot);
    c.text(valueText(idOf(i.param), state.normalized), i.x + 10, i.y + 19, 14, ink, Align::Left, true);
    c.line(x - 4, y - 2, x, y + 2, ink, 2);
    c.line(x + 4, y - 2, x, y + 2, ink, 2);
    c.text(i.label, i.x + i.w / 2, i.labelY, 12, dim ? color::faded : color::print, Align::Center);
}

void drawPush(CDrawContext& context, const layout::Push& i, const PartState& state) {
    Canvas c(context);
    const bool on = state.normalized >= .5;
    const double d = on ? 1 : 0;
    c.rect(i.x - 2, i.y - 2, i.w + 4, i.h + 4, color::groove);
    c.rect(i.x, i.y, i.w, i.h, on ? color::buttonShade : color::buttonLight);
    c.rect(i.x + 1, i.y + 1 + d, i.w - 1 - d, i.h - 1 - d, on ? color::button : color::buttonShade);
    c.rect(i.x + 1, i.y + 1 + d, i.w - 2, i.h - 3, color::button);
    c.rect(i.x + i.w + 10, i.y + 8, 14, 8, color::slot);
    c.rect(i.x + i.w + 11, i.y + 9, 12, 6, on ? color::ledOn : color::ledOff);
    c.text(i.label, i.x + i.w / 2, i.y + i.h + 20, 12, color::print, Align::Center);
}

void drawHint(CDrawContext& context, const layout::Hint& i) {
    Canvas(context).text(i.text, i.x, i.y, i.size, color::print, Align::Center);
}

namespace {

void drawBackground(CDrawContext& context) {
    drawBody(context);
    for (const auto& i : layout::kTitle) drawTitle(context, i);
    for (const auto& i : layout::kLouver) drawLouver(context, i);
    for (const auto& i : layout::kPanel) drawPanel(context, i);
    for (const auto& i : layout::kHint) drawHint(context, i);
}

class BackgroundView final : public CView {
public:
    explicit BackgroundView(const CRect& area) : CView(area) { setMouseEnabled(false); }
    void draw(CDrawContext* context) override {
        drawBackground(*context);
        setDirty(false);
    }
};

}  // namespace

void drawAll(CDrawContext& context, const std::function<double(ParamId)>& normalized) {
    const bool isSync = normalized(ParamId::IntervalMode) >= .5;
    const auto state = [&](int param) {
        const ParamId id = idOf(param);
        return PartState{normalized(id), isDimmed(id, isSync ? IntervalMode::Sync : IntervalMode::Time)};
    };
    drawBackground(context);
    for (const auto& i : layout::kKnob) drawKnob(context, i, state(i.param));
    for (const auto& i : layout::kSlide) drawSlide(context, i, state(i.param));
    for (const auto& i : layout::kMenu) drawMenu(context, i, state(i.param));
    for (const auto& i : layout::kPush) drawPush(context, i, state(i.param));
}

namespace {

// 1 px で動く量と、ホイール 1 刻みの量。mock.html と同じ。
constexpr double kDragStep = 1.0 / 200, kDragStepFine = 1.0 / 2000;
constexpr double kWheelStep = .02, kWheelStepFine = .002;

// 絵は目盛りやラベルの分だけ広いので、押せる範囲を部品の本体に絞る。
template <class Item>
CRect bodyOf(const Item& i) {
    return CRect(CPoint(i.x, i.y), CPoint(i.w, i.h));
}

void setCursor(CView& view, CCursorType cursor) {
    if (CFrame* frame = view.getFrame()) frame->setCursor(cursor);
}

// 開始・変更・終了が必ず 1 組になる、1 回きりの変更。
void changeOnce(CControl& control, double normalized) {
    control.beginEdit();
    control.setValueNormalized(static_cast<float>(normalized));
    control.valueChanged();
    control.endEdit();
    control.invalid();
}

}  // namespace

KnobView::KnobView(const CRect& area, IControlListener* listener, const PartHost& host,
                   const layout::Knob& item)
    : CControl(area, listener, item.param), host_(host), item_(item), id_(idOf(item.param)) {
    setMouseableArea(bodyOf(item));
    setTransparency(true);
}

void KnobView::setMode(IntervalMode mode) {
    isDim_ = isDimmed(id_, mode);
    invalid();
}

void KnobView::draw(CDrawContext* context) {
    drawKnob(*context, item_, {host_.valueOf(id_), isDim_});
    setDirty(false);
}

template <class Item>
SwitchView<Item>::SwitchView(const CRect& area, IControlListener* listener, const Item& item,
                             DrawFunction drawItem)
    : CControl(area, listener, item.param), item_(item), drawItem_(drawItem) {
    setMouseableArea(bodyOf(item));
    setTransparency(true);
}

template <class Item>
void SwitchView<Item>::draw(CDrawContext* context) {
    drawItem_(*context, item_, {getValueNormalized(), false});
    setDirty(false);
}

MenuView::MenuView(const CRect& area, IControlListener* listener, const layout::Menu& item)
    : CControl(area, listener, item.param), item_(item), id_(idOf(item.param)) {
    setMouseableArea(bodyOf(item));
    setTransparency(true);
}

void MenuView::setMode(IntervalMode mode) {
    isDim_ = isDimmed(id_, mode);
    invalid();
}

void MenuView::draw(CDrawContext* context) {
    drawMenu(*context, item_, {getValueNormalized(), isDim_});
    setDirty(false);
}

void KnobView::onMouseDownEvent(MouseDownEvent& event) {
    if (!event.buttonState.isLeft()) return;
    invalidMouseWheelEditTimer(this);
    event.consumed = true;
    if (event.clickCount == 2) {
        changeOnce(*this, plainToNormalized(id_, findParam(id_)->defaultPlain));
        event.ignoreFollowUpMoveAndUpEvents(true);
        return;
    }
    isDragging_ = true;
    lastY_ = event.mousePosition.y;
    position_ = getValueNormalized();
    beginEdit();
}

void KnobView::onMouseMoveEvent(MouseMoveEvent& event) {
    if (!isDragging_) return;
    event.consumed = true;
    // 窓の外で離されると MouseUp が来ないことがある。
    if (!event.buttonState.has(MouseButton::Left)) return finishDrag();
    const bool isFine = event.modifiers.has(ModifierKey::Shift);
    const double y = event.mousePosition.y;
    moveBy((lastY_ - y) * (isFine ? kDragStepFine : kDragStep));
    lastY_ = y;
}

void KnobView::onMouseUpEvent(MouseUpEvent& event) {
    if (!isDragging_) return;
    finishDrag();
    event.consumed = true;
}

void KnobView::onMouseCancelEvent(MouseCancelEvent& event) {
    finishDrag();
    event.consumed = true;
}

void KnobView::onMouseWheelEvent(MouseWheelEvent& event) {
    event.consumed = true;
    if (host_.ignoresWheel()) return;
    const double delta = event.deltaY != 0 ? event.deltaY : event.deltaX;
    if (isDragging_ || delta == 0) return;
    const int steps = findParam(id_)->stepCount;
    const bool isFine = event.modifiers.has(ModifierKey::Shift);
    const double step = steps > 0 ? 1.0 / steps : isFine ? kWheelStepFine : kWheelStep;
    const double now = getValueNormalized();
    // 段の途中まで溜めた位置は、外から値が変わったら捨てる。
    const double kept = plainToNormalized(id_, normalizedToPlain(id_, position_));
    if (std::fabs(kept - now) > 1e-6) position_ = now;
    onMouseWheelEditing(this);
    moveBy(delta * step);
}

void KnobView::onMouseEnterEvent(MouseEnterEvent&) { setCursor(*this, kCursorVSize); }
void KnobView::onMouseExitEvent(MouseExitEvent&) { setCursor(*this, kCursorDefault); }

void KnobView::moveBy(double delta) {
    position_ = std::clamp(position_ + delta, 0.0, 1.0);
    const float before = getValue();
    setValueNormalized(static_cast<float>(plainToNormalized(id_, normalizedToPlain(id_, position_))));
    if (getValue() == before) return;
    valueChanged();
    invalid();
}

void KnobView::finishEdit() {
    finishDrag();
    invalidMouseWheelEditTimer(this);
}

void KnobView::finishDrag() {
    if (!isDragging_) return;
    isDragging_ = false;
    endEdit();
}

template <class Item>
void SwitchView<Item>::onMouseDownEvent(MouseDownEvent& event) {
    if (!event.buttonState.isLeft()) return;
    changeOnce(*this, getValueNormalized() >= .5f ? 0 : 1);
    event.consumed = true;
    event.ignoreFollowUpMoveAndUpEvents(true);
}

template <class Item>
void SwitchView<Item>::onMouseEnterEvent(MouseEnterEvent&) {
    setCursor(*this, kCursorHand);
}
template <class Item>
void SwitchView<Item>::onMouseExitEvent(MouseExitEvent&) {
    setCursor(*this, kCursorDefault);
}

SharedPointer<COptionMenu> MenuView::createMenu() const {
    auto menu = makeOwned<COptionMenu>(CRect(), nullptr, -1, nullptr, nullptr, COptionMenu::kCheckStyle);
    const int last = findParam(id_)->stepCount;
    for (int i = 0; i <= last; ++i) menu->addEntry(UTF8String(plainToText(id_, i)));
    menu->setValue(static_cast<float>(normalizedToPlain(id_, getValueNormalized())));
    return menu;
}

void MenuView::choose(int index) {
    if (index >= 0) changeOnce(*this, plainToNormalized(id_, index));
}

void MenuView::popup() {
    if (!getFrame()) return;
    // 自分の範囲はラベルまであるので、押せる部分のすぐ下に出す。位置は拡大前の座標で渡す。
    const CPoint where(item_.x, item_.y + item_.h + 2);
    const auto self = shared(this);
    createMenu()->popup(getFrame(), where, [self](COptionMenu* menu) {
        // メニューを出している間に画面が閉じていたら、伝える相手がもういない。
        if (self->getFrame()) self->choose(menu->getLastResult());
    });
}

void MenuView::onMouseDownEvent(MouseDownEvent& event) {
    if (!event.buttonState.isLeft()) return;
    getFrame()->doAfterEventProcessing([self = shared(this)] { self->popup(); });
    event.consumed = true;
    event.ignoreFollowUpMoveAndUpEvents(true);
}

void MenuView::onMouseEnterEvent(MouseEnterEvent&) { setCursor(*this, kCursorHand); }
void MenuView::onMouseExitEvent(MouseExitEvent&) { setCursor(*this, kCursorDefault); }

namespace {

template <class Item, std::size_t N>
const Item* findItem(const Item (&items)[N], std::int32_t param) {
    const auto it = std::find_if(std::begin(items), std::end(items),
                                 [param](const Item& i) { return i.param == param; });
    return it != std::end(items) ? it : nullptr;
}

}  // namespace

CView* createPart(const std::string& name, const CRect& area, IControlListener* listener,
                  const PartHost& host, std::int32_t tag) {
    if (name == "background") return new BackgroundView(area);
    if (name == "knob") {
        if (const auto* i = findItem(layout::kKnob, tag)) return new KnobView(area, listener, host, *i);
    } else if (name == "slide") {
        if (const auto* i = findItem(layout::kSlide, tag))
            return new SwitchView<layout::Slide>(area, listener, *i, drawSlide);
    } else if (name == "menu") {
        if (const auto* i = findItem(layout::kMenu, tag)) return new MenuView(area, listener, *i);
    } else if (name == "push") {
        if (const auto* i = findItem(layout::kPush, tag))
            return new SwitchView<layout::Push>(area, listener, *i, drawPush);
    }
    return nullptr;
}

}  // namespace rpb::gui

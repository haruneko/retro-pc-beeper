#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include "gui/layout_generated.h"
#include "rpb/params.h"
#include "vstgui/lib/cdrawcontext.h"
#include "vstgui/lib/controls/ccontrol.h"
#include "vstgui/lib/controls/coptionmenu.h"

namespace rpb::gui {

// ---- 絵。ui/mock.html の同じ名前の関数と 1 対 1 で合わせる(DESIGN §7.3)。

struct PartState {
    double normalized = 0.0;
    bool isDim = false;  // Interval Mode で使わない側
};

void drawBody(VSTGUI::CDrawContext& context);
void drawTitle(VSTGUI::CDrawContext& context, const layout::Title& i);
void drawLouver(VSTGUI::CDrawContext& context, const layout::Louver& i);
void drawPanel(VSTGUI::CDrawContext& context, const layout::Panel& i);
void drawKnob(VSTGUI::CDrawContext& context, const layout::Knob& i, const PartState& state);
void drawSlide(VSTGUI::CDrawContext& context, const layout::Slide& i, const PartState& state);
void drawMenu(VSTGUI::CDrawContext& context, const layout::Menu& i, const PartState& state);
void drawPush(VSTGUI::CDrawContext& context, const layout::Push& i, const PartState& state);
void drawHint(VSTGUI::CDrawContext& context, const layout::Hint& i);

bool isDimmed(ParamId id, IntervalMode mode) noexcept;

// 1 枚に全部描く。normalized は ID から正規化値を返す。
void drawAll(VSTGUI::CDrawContext& context, const std::function<double(ParamId)>& normalized);

// ---- 部品

class KnobView;

// 部品だけではできないことを頼む相手。Editor がこれになる。
class PartHost {
public:
    virtual ~PartHost() = default;
    // 今の正規化値。CControl の値は float なので、表示が DAW と食い違うことがある。
    virtual double valueOf(ParamId id) const = 0;
    // 数値の入力欄が開いている間は、ホイールを効かせない。
    virtual bool ignoresWheel() const = 0;
    // つまみが掴まれた。この後の動きと離れは host が受け、dragTo と finishEdit で伝える。
    virtual void onGrab(KnobView& knob) = 0;
    // マウスの下にあるもののカーソル。掴んでいる間は、離すまで見た目を変えない。
    virtual void showCursor(VSTGUI::CCursorType cursor) = 0;
};

// Interval Mode によって薄く描く部品。
class Dimmable {
public:
    virtual ~Dimmable() = default;
    virtual void setMode(IntervalMode mode) = 0;
};

// 縦ドラッグ、ホイール、ダブルクリックで動かす。
class KnobView final : public VSTGUI::CControl,
                       public Dimmable,
                       private VSTGUI::CMouseWheelEditingSupport {
public:
    KnobView(const VSTGUI::CRect& area, VSTGUI::IControlListener* listener, PartHost& host,
             const layout::Knob& item);

    ParamId id() const { return id_; }
    void dragTo(const VSTGUI::CPoint& at, bool isFine);
    // ドラッグかホイールの操作が続いていれば、その場で終わりを伝える。
    void finishEdit();

    void setMode(IntervalMode mode) override;
    void draw(VSTGUI::CDrawContext* context) override;
    void onMouseDownEvent(VSTGUI::MouseDownEvent& event) override;
    void onMouseWheelEvent(VSTGUI::MouseWheelEvent& event) override;
    void onMouseEnterEvent(VSTGUI::MouseEnterEvent& event) override;
    void onMouseExitEvent(VSTGUI::MouseExitEvent& event) override;

    CLASS_METHODS_NOCOPY(KnobView, CControl)

private:
    void moveBy(double delta);

    PartHost& host_;
    const layout::Knob& item_;
    const ParamId id_;
    bool isDim_ = false;
    bool isDragging_ = false;
    double lastY_ = 0.0;
    double position_ = 0.0;  // 段に丸める前の位置。ゆっくり動かしても進むように持つ
};

// クリックで 0 と 1 が入れ替わる。Item は layout::Slide か layout::Push。
template <class Item>
class SwitchView final : public VSTGUI::CControl {
public:
    using DrawFunction = void (*)(VSTGUI::CDrawContext&, const Item&, const PartState&);
    SwitchView(const VSTGUI::CRect& area, VSTGUI::IControlListener* listener, PartHost& host, const Item& item,
               DrawFunction drawItem);

    void draw(VSTGUI::CDrawContext* context) override;
    void onMouseDownEvent(VSTGUI::MouseDownEvent& event) override;
    void onMouseEnterEvent(VSTGUI::MouseEnterEvent& event) override;
    void onMouseExitEvent(VSTGUI::MouseExitEvent& event) override;

    CLASS_METHODS_NOCOPY(SwitchView, CControl)

private:
    PartHost& host_;
    const Item& item_;
    const DrawFunction drawItem_;
};

// クリックで OS のメニューを出す。
class MenuView final : public VSTGUI::CControl, public Dimmable {
public:
    MenuView(const VSTGUI::CRect& area, VSTGUI::IControlListener* listener, PartHost& host,
             const layout::Menu& item);

    // 今の値に印の付いた一覧。
    VSTGUI::SharedPointer<VSTGUI::COptionMenu> createMenu() const;
    // 一覧で選ばれた番号。負なら何もしない。
    void choose(int index);

    void setMode(IntervalMode mode) override;
    void draw(VSTGUI::CDrawContext* context) override;
    void onMouseDownEvent(VSTGUI::MouseDownEvent& event) override;
    void onMouseEnterEvent(VSTGUI::MouseEnterEvent& event) override;
    void onMouseExitEvent(VSTGUI::MouseExitEvent& event) override;

    CLASS_METHODS_NOCOPY(MenuView, CControl)

private:
    void popup();

    PartHost& host_;
    const layout::Menu& item_;
    const ParamId id_;
    bool isDim_ = false;
};

// uidesc の custom-view-name(background と、mock.html の部品の種類)から作る。
// 知らない名前や、配置に無いパラメータなら nullptr。
VSTGUI::CView* createPart(const std::string& name, const VSTGUI::CRect& area,
                          VSTGUI::IControlListener* listener, PartHost& host, std::int32_t tag);

}  // namespace rpb::gui

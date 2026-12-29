#include "gui/editor.h"

#include <string>

#include "gui/views.h"
#include "vstgui/lib/cframe.h"
#include "vstgui/plugin-bindings/vst3editor.h"
#include "vstgui/uidescription/uiattributes.h"

using namespace VSTGUI;

namespace rpb::gui {

namespace {

constexpr char kTemplate[] = "view";
constexpr auto kModeId = static_cast<Steinberg::Vst::ParamID>(ParamId::IntervalMode);

// 部品とパラメータの結び付けは VST3Editor がする。ここは部品の生成と、薄く描く側の更新だけ。
class Editor final : public VST3Editor, private PartHost {
public:
    explicit Editor(Steinberg::Vst::EditController* controller)
        : VST3Editor(controller, kTemplate, "editor.uidesc") {}

    bool isValid() const { return getUIDescription()->getViewAttributes(kTemplate) != nullptr; }

    CView* createView(const UIAttributes& attributes, const IUIDescription* desc) override {
        const std::string* name = attributes.getAttributeValue(IUIDescription::kCustomViewName);
        CPoint origin, size;
        if (!name || !attributes.getPointAttribute("origin", origin) ||
            !attributes.getPointAttribute("size", size)) {
            return nullptr;
        }
        const std::string* tagName = attributes.getAttributeValue("control-tag");
        const int32_t tag = tagName ? desc->getTagForName(tagName->c_str()) : -1;
        CView* view = createPart(*name, CRect(origin, size), this, *this, tag);
        if (auto* part = dynamic_cast<Dimmable*>(view)) part->setMode(mode());
        return view;
    }

    // ホストからの変更も、部品の valueChanged を通ってここに来る。
    void valueChanged(CControl* control) override {
        VST3Editor::valueChanged(control);
        if (control->getTag() != static_cast<int32_t>(kModeId)) return;
        forEachPart([this](CView* view) {
            if (auto* part = dynamic_cast<Dimmable*>(view)) part->setMode(mode());
        });
    }

    void PLUGIN_API close() override {
        // 基底は先に結び付きを切るので、操作の途中で閉じると終わりがホストに伝わらない。
        forEachPart([](CView* view) {
            auto* control = dynamic_cast<CControl*>(view);
            while (control && control->isEditing()) control->endEdit();
        });
        VST3Editor::close();
    }

    Steinberg::tresult PLUGIN_API setContentScaleFactor(ScaleFactor factor) override {
        const Steinberg::tresult result = VST3Editor::setContentScaleFactor(factor);
        // 窓を作る前に大きさを尋ねるホストにも、拡大後の大きさを答える。
        if (!getFrame()) {
            CPoint size, unused;
            getEditorSizeConstrains(size, unused);
            rect.right = rect.left + static_cast<Steinberg::int32>(size.x * getAbsScaleFactor());
            rect.bottom = rect.top + static_cast<Steinberg::int32>(size.y * getAbsScaleFactor());
        }
        return result;
    }

private:
    double valueOf(ParamId id) const override {
        return getController()->getParamNormalized(static_cast<Steinberg::Vst::ParamID>(id));
    }

    IntervalMode mode() const {
        const double normalized = getController()->getParamNormalized(kModeId);
        return static_cast<IntervalMode>(
            static_cast<int>(normalizedToPlain(ParamId::IntervalMode, normalized)));
    }

    template <class F>
    void forEachPart(F f) {
        CView* root = getFrame() ? getFrame()->getView(0) : nullptr;
        if (auto* container = root ? root->asViewContainer() : nullptr) container->forEachChild(f);
    }
};

}  // namespace

Steinberg::IPlugView* createEditor(Steinberg::Vst::EditController& controller) {
    auto* editor = new Editor(&controller);
    if (editor->isValid()) return editor;
    editor->release();
    return nullptr;
}

}  // namespace rpb::gui

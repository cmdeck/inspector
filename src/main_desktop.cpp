#include "cmdeck/inspector/inspector_workbench.hpp"

#include "guikit/core.hpp"
#include "guikit/native.hpp"

namespace {

class DesktopInspectorWindow final : public guikit::MainWindow {
public:
    DesktopInspectorWindow()
        : guikit::MainWindow({
              .title = "CMDeck Inspector",
              .width = 1360,
              .height = 840,
              .minWidth = 640,
              .minHeight = 420,
              .initialThemeMode = guikit::ThemeMode::Dark
          }) {
        m_workbench.FileSource().SetWakeCallback([this]() { this->WakeUp(); });
    }

    ~DesktopInspectorWindow() override {
        m_workbench.FileSource().SetWakeCallback({});
    }

    cmdeck::inspector::InspectorWorkbench& Workbench() noexcept { return m_workbench; }

protected:
    void OnRender(guikit::Context& ui) override {
        m_workbench.Render(ui);
    }

private:
    cmdeck::inspector::InspectorWorkbench m_workbench{};
};

} // namespace

int main(int argc, char* argv[]) {
    DesktopInspectorWindow win{};
    for (keel::i32 i = 1; i < argc; ++i) {
        if (argv[i] == nullptr) {
            continue;
        }
        const keel::StringRef arg(argv[i]);
        if (arg.empty() || arg[0] == '-') {
            continue;
        }
        win.Workbench().OpenFile(arg);
    }
    return win.Run();
}

#include "cmdeck/inspector/inspector_workbench.hpp"

#include "guikit/core.hpp"
#include "keel/keel.h"

#if defined(TEST_CMDECK_INSPECTOR_HAS_SW)
#include "guikit/sw.hpp"
#endif

namespace {

static keel::i32 g_failures = 0;

#define CHECK(cond)                                                                  \
    do {                                                                             \
        if (!(cond)) {                                                               \
            keel::eprintln("[FAIL] {} ({}:{})", #cond, __FILE__, __LINE__);          \
            ++g_failures;                                                            \
        }                                                                            \
    } while (0)

void TestWorkbenchTabsSplitAndCsvExport() {
    auto tmpDirRes = keel::fs_temp_dir();
    if (!tmpDirRes) {
        ++g_failures;
        return;
    }
    const keel::String dir = keel::format("{}/cmdeck_inspector_test", tmpDirRes.value().as_ref());
    keel::discard(keel::fs_create_dirs(dir.as_ref()));

    const keel::String csv1 = keel::format("{}/run_a.csv", dir.as_ref());
    const keel::String csv2 = keel::format("{}/run_b.csv", dir.as_ref());
    const keel::String recentFile = keel::format("{}/recent.txt", dir.as_ref());
    const keel::String exportPath = keel::format("{}/exported_slice.csv", dir.as_ref());

    const keel::StringRef bodyA = "FreqHz,MagDb\n100,-3.0\n200,-6.0\n";
    const keel::StringRef bodyB = "FreqHz,MagDb\n100,-2.5\n200,-5.1\n";
    CHECK(keel::fs_write_file(
        csv1.as_ref(),
        keel::ByteRef(reinterpret_cast<const keel::u8*>(bodyA.data()), bodyA.size())
    ).is_ok());
    CHECK(keel::fs_write_file(
        csv2.as_ref(),
        keel::ByteRef(reinterpret_cast<const keel::u8*>(bodyB.data()), bodyB.size())
    ).is_ok());

    cmdeck::inspector::InspectorWorkbenchConfig cfg{};
    cfg.asyncFileWorker = false;
    cfg.recentFilesStorePath = recentFile.clone();
    cfg.persistRecentFiles = true;

    cmdeck::inspector::InspectorWorkbench wb(cfg);
    CHECK(wb.TabCount() == 0u);

    guikit::Context ui{};
    guikit::NullCanvas nc{};
#if defined(TEST_CMDECK_INSPECTOR_HAS_SW)
    auto sw = guikit::sw::CreateSwCanvas(false);
    guikit::ICanvas& canvas = sw ? *sw : static_cast<guikit::ICanvas&>(nc);
#else
    guikit::ICanvas& canvas = nc;
#endif
    ui.BindCanvas(&canvas);

    // Render empty welcome state
    ui.BeginFrame(guikit::Vec2{1100.0f, 720.0f}, 1.0f);
    wb.Render(ui);
    ui.EndFrame(canvas);

    // Open two tabs & verify deduplication + recent files
    wb.OpenFile(csv1.as_ref());
    wb.OpenFile(csv2.as_ref());
    wb.OpenFile(csv1.as_ref());
    CHECK(wb.TabCount() == 2u);
    CHECK(wb.ActiveTabIndex() == 0);
    CHECK(wb.RecentFiles().size() >= 2u);

    for (keel::u32 f = 0u; f < 2u; ++f) {
        ui.BeginFrame(guikit::Vec2{1100.0f, 720.0f}, 1.0f);
        wb.Render(ui);
        ui.EndFrame(canvas);
    }

    // Export active slice to CSV
    keel::String expErr{};
    CHECK(wb.ExportActiveSliceCsv(exportPath.as_ref(), 100u, 100u, &expErr));
    auto exportedBytes = keel::fs_read_file(exportPath.as_ref());
    CHECK(static_cast<bool>(exportedBytes));
    CHECK(exportedBytes.value().size() > 10u);

    // Export active slice to TSV via ActiveInspector()
    CHECK(wb.ActiveInspector() != nullptr);
    const keel::String tsvPath = keel::format("{}/exported_slice.tsv", dir.as_ref());
    CHECK(wb.ActiveInspector()->ExportDelimitedSlice(wb.FileSource(), tsvPath.as_ref(), '\t', 100u, 100u, &expErr));
    auto tsvBytes = keel::fs_read_file(tsvPath.as_ref());
    CHECK(static_cast<bool>(tsvBytes) && tsvBytes.value().size() > 10u);

    wb.CloseTab(0u);
    CHECK(wb.TabCount() == 1u);
    wb.CloseAllTabs();
    CHECK(wb.TabCount() == 0u);

    ui.ClearCanvas();
}

} // namespace

int main() {
    TestWorkbenchTabsSplitAndCsvExport();
    if (g_failures == 0) {
        keel::println("[PASS] test_cmdeck_inspector (0 failures)");
        return 0;
    }
    keel::eprintln("[FAIL] test_cmdeck_inspector ({} failures)", g_failures);
    return 1;
}

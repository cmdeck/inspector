#pragma once

#include "guikit/context.hpp"
#include "guikit/inspector.hpp"
#include "keel/array.h"
#include "keel/core.h"
#include "keel/ref.h"
#include "keel/smart_ptr.h"
#include "keel/string.h"

namespace cmdeck::inspector {

/// Configuration options for `InspectorWorkbench`.
struct InspectorWorkbenchConfig {
    bool asyncFileWorker = true;
    keel::String recentFilesStorePath{}; ///< Optional path for persisting MRU file list (auto-resolved on desktop if empty)
    keel::String defaultOpenDirectory{}; ///< Optional starting folder for Open/Export file dialogs
    bool persistRecentFiles = true;
};

/// Standalone & embeddable multi-tab scientific Data, Signal, Image & DICOM Inspector Workbench.
/// Supports multiple open file tabs, side-by-side Split Compare mode, persistent Recent Files,
/// live file reload, and 2D slice CSV export — with zero `numkit` or OS kernel dependency.
class InspectorWorkbench {
public:
    explicit InspectorWorkbench(const InspectorWorkbenchConfig& cfg = {});
    ~InspectorWorkbench() noexcept;

    InspectorWorkbench(const InspectorWorkbench&) = delete;
    InspectorWorkbench& operator=(const InspectorWorkbench&) = delete;

    /// Opens `filePath` in a new tab (or focuses the existing tab if already open).
    void OpenFile(keel::StringRef filePath);

    /// Opens `filePath` specifically inside the secondary Split Compare pane (enabling Split Compare).
    void OpenCompareFile(keel::StringRef filePath);

    /// Closes the tab at `tabIndex`.
    void CloseTab(keel::usize tabIndex);
    void CloseAllTabs();

    /// Reloads the active file from disk (dropping cached tiles/planes).
    void RefreshActive();

    /// Exports up to `maxRows x maxCols` of the active tab's 2D tensor/table/image slice to `destCsvPath`.
    bool ExportActiveSliceCsv(
        keel::StringRef destCsvPath,
        keel::u32 maxRows = 4096u,
        keel::u32 maxCols = 512u,
        keel::String* outError = nullptr
    );

    [[nodiscard]] keel::usize TabCount() const noexcept;
    [[nodiscard]] keel::i32 ActiveTabIndex() const noexcept { return m_activeTab; }
    [[nodiscard]] keel::StringRef ActiveFilePath() const noexcept;

    [[nodiscard]] bool IsSplitCompare() const noexcept { return m_splitCompare; }
    void SetSplitCompare(bool enabled) noexcept;

    [[nodiscard]] keel::ArrayRef<keel::String> RecentFiles() const noexcept { return m_recentFiles.as_ref(); }
    void ClearRecentFiles();
    void SetDefaultOpenDirectory(keel::StringRef dir);
    void SetRecentFilesStorePath(keel::StringRef storePath);

    [[nodiscard]] guikit::inspector::FileInspectSource& FileSource() noexcept { return m_source; }

    void Render(guikit::Context& ui);

private:
    struct OpenDocumentTab {
        keel::String filePath{};
        keel::String label{};
        keel::UniquePtr<guikit::inspector::InspectorView> view{};
    };

    void LoadRecentFiles();
    void SaveRecentFiles() const;
    void RecordRecentFile(keel::StringRef filePath);
    void TriggerOpenDialog(guikit::Context& ui, bool forComparePane);
    void TriggerExportCsvDialog(guikit::Context& ui);

    InspectorWorkbenchConfig m_cfg{};
    guikit::inspector::FileInspectSource m_source;
    keel::Array<OpenDocumentTab> m_tabs{};
    keel::i32 m_activeTab = -1;

    bool m_splitCompare = false;
    keel::f32 m_splitRatio = 0.50f;
    keel::String m_comparePath{};
    guikit::inspector::InspectorView m_compareView{};

    keel::Array<keel::String> m_recentFiles{};
    keel::String m_statusMsg{};
};

} // namespace cmdeck::inspector

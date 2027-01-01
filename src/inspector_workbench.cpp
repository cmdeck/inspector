#include "cmdeck/inspector/inspector_workbench.hpp"

#include "guikit/core.hpp"
#include "keel/format.h"
#include "keel/fs.h"

namespace cmdeck::inspector {

namespace {

constexpr guikit::FileDialogFilter kInspectorFileFilters[2] = {
    {
        .name = "All Inspectable Data, Archives & Media",
        .pattern = "*.mat;*.fig;*.h5;*.hdf5;*.he5;*.nde;*.zip;*.tar;*.tgz;*.txz;*.7z;*.json;*.xml;*.md;*.wav;*.flac;*.mp3;*.aiff;*.caf;*.png;*.jpg;*.jpeg;*.webp;*.tif;*.tiff;*.bmp;*.gif;*.dcm;*.dicom;*.csv;*.tsv;*.xls;*.xlsx"
    },
    {
        .name = "All Files (Text & Hex)",
        .pattern = "*.*"
    }
};

keel::String ResolveDefaultRecentStorePath() {
    auto cfgDir = keel::fs_config_dir();
    if (!cfgDir) {
        return {};
    }
    const keel::String dir = keel::format("{}/cmdeck", cfgDir.value().as_ref());
    keel::discard(keel::fs_create_dirs(dir.as_ref()));
    return keel::format("{}/inspector_recent.txt", dir.as_ref());
}

} // namespace

InspectorWorkbench::InspectorWorkbench(const InspectorWorkbenchConfig& cfg)
    : m_cfg(), m_source(cfg.asyncFileWorker) {
    m_cfg.asyncFileWorker = cfg.asyncFileWorker;
    m_cfg.persistRecentFiles = cfg.persistRecentFiles;
    m_cfg.defaultOpenDirectory = cfg.defaultOpenDirectory.clone();
    m_cfg.recentFilesStorePath = cfg.recentFilesStorePath.empty()
        ? (cfg.persistRecentFiles ? ResolveDefaultRecentStorePath() : keel::String{})
        : cfg.recentFilesStorePath.clone();
    if (m_cfg.persistRecentFiles) {
        LoadRecentFiles();
    }
}

InspectorWorkbench::~InspectorWorkbench() noexcept = default;

keel::usize InspectorWorkbench::TabCount() const noexcept {
    return m_tabs.size();
}

keel::StringRef InspectorWorkbench::ActiveFilePath() const noexcept {
    if (m_activeTab >= 0 && keel::as<keel::usize>(m_activeTab) < m_tabs.size()) {
        return m_tabs[keel::as<keel::usize>(m_activeTab)].filePath.as_ref();
    }
    return {};
}

void InspectorWorkbench::SetSplitCompare(bool enabled) noexcept {
    m_splitCompare = enabled;
    if (m_splitCompare && !m_compareView.HasTarget()) {
        if (!m_tabs.empty()) {
            const keel::usize fallbackIdx = (m_tabs.size() >= 2u && m_activeTab == 0) ? 1u : 0u;
            m_comparePath = m_tabs[fallbackIdx].filePath.clone();
            m_compareView.OpenTarget(m_comparePath.as_ref());
        }
    }
    if (!m_splitCompare) {
        m_compareView.StopSignalPlayback();
    }
}

void InspectorWorkbench::OpenFile(keel::StringRef filePath) {
    if (filePath.empty()) {
        return;
    }
    for (keel::usize i = 0u; i < m_tabs.size(); ++i) {
        if (m_tabs[i].filePath.as_ref() == filePath) {
            m_activeTab = keel::as<keel::i32>(i);
            RecordRecentFile(filePath);
            return;
        }
    }

    OpenDocumentTab tab{};
    tab.filePath = keel::String::from(filePath);
    const keel::StringRef base = keel::path_basename(filePath);
    tab.label = base.empty() ? keel::String::from(filePath) : keel::String::from(base);
    tab.view = keel::make_unique<guikit::inspector::DataInspector>();
    tab.view->OpenTarget(filePath);

    m_tabs.push_back(keel::move(tab));
    m_activeTab = keel::as<keel::i32>(m_tabs.size() - 1u);
    RecordRecentFile(filePath);
}

void InspectorWorkbench::OpenCompareFile(keel::StringRef filePath) {
    if (filePath.empty()) {
        return;
    }
    if (m_tabs.empty()) {
        OpenFile(filePath);
        return;
    }
    m_splitCompare = true;
    m_comparePath = keel::String::from(filePath);
    m_compareView.OpenTarget(filePath);
    RecordRecentFile(filePath);
}

void InspectorWorkbench::CloseTab(keel::usize tabIndex) {
    if (tabIndex >= m_tabs.size()) {
        return;
    }
    if (m_tabs[tabIndex].view) {
        m_tabs[tabIndex].view->Clear();
    }
    m_tabs.erase(tabIndex);
    if (m_tabs.empty()) {
        m_activeTab = -1;
        m_splitCompare = false;
        m_compareView.Clear();
    } else if (m_activeTab >= keel::as<keel::i32>(m_tabs.size())) {
        m_activeTab = keel::as<keel::i32>(m_tabs.size() - 1u);
    }
}

void InspectorWorkbench::CloseAllTabs() {
    for (keel::usize i = 0u; i < m_tabs.size(); ++i) {
        if (m_tabs[i].view) {
            m_tabs[i].view->Clear();
        }
    }
    m_tabs.clear();
    m_activeTab = -1;
    m_splitCompare = false;
    m_compareView.Clear();
}

void InspectorWorkbench::RefreshActive() {
    const keel::StringRef activePath = ActiveFilePath();
    if (!activePath.empty()) {
        m_source.InvalidateFile(activePath);
    }
    if (m_splitCompare && !m_comparePath.empty()) {
        m_source.InvalidateFile(m_comparePath.as_ref());
    }
}

bool InspectorWorkbench::ExportActiveSliceCsv(
    keel::StringRef destCsvPath,
    keel::u32 maxRows,
    keel::u32 maxCols,
    keel::String* outError
) {
    if (m_activeTab < 0 || keel::as<keel::usize>(m_activeTab) >= m_tabs.size()) {
        if (outError) *outError = keel::String::from("No active document tab");
        return false;
    }
    auto& activeView = *m_tabs[keel::as<keel::usize>(m_activeTab)].view;
    const bool wasAsync = m_source.IsAsyncEnabled();
    if (wasAsync) {
        m_source.SetAsyncEnabled(false);
    }

    guikit::inspector::InspectNodeSnapshot snap{};
    bool pending = false;
    const bool gotNode = m_source.QueryNode(activeView.RootUri(), activeView.Path(), snap, pending);
    if (!gotNode || !snap.ok || !snap.CanViewAs(guikit::inspector::InspectViewMask::Tensor)) {
        if (wasAsync) m_source.SetAsyncEnabled(true);
        if (outError) *outError = keel::String::from("Active node does not expose a 2D slice or table");
        return false;
    }

    guikit::inspector::InspectSliceSpec slice = activeView.Tensor().SliceSpec().Clone();
    slice.NormalizeForDims(snap.tensor.dims.as_ref());
    const keel::u64 totalRows = snap.tensor.RowsForAxes(slice.rowDim);
    const keel::u64 totalCols = snap.tensor.ColsForAxes(slice.colDim);
    const keel::u32 rCnt = keel::as<keel::u32>(totalRows > maxRows ? maxRows : totalRows);
    const keel::u32 cCnt = keel::as<keel::u32>(totalCols > maxCols ? maxCols : totalCols);

    guikit::inspector::InspectTensorTile tile{};
    const bool gotTile = m_source.QueryTensorTile(
        activeView.RootUri(),
        activeView.Path(),
        slice,
        0u,
        0u,
        rCnt,
        cCnt,
        tile,
        pending
    );
    if (wasAsync) {
        m_source.SetAsyncEnabled(true);
    }
    if (!gotTile) {
        if (outError) *outError = keel::String::from("Failed to read tensor slice");
        return false;
    }

    keel::String csv{};
    if (snap.tensor.isTable && !snap.tensor.tableColumns.empty()) {
        for (keel::u32 c = 0u; c < tile.colCount; ++c) {
            if (c > 0u) csv.push_back(',');
            if (c < snap.tensor.tableColumns.size()) {
                csv.append(snap.tensor.tableColumns[c].name.as_ref());
            } else {
                csv.append(keel::format("Col{}", c + 1u).as_ref());
            }
        }
        csv.push_back('\n');
    }

    for (keel::u32 r = 0u; r < tile.rowCount; ++r) {
        if (r > 0u) csv.push_back('\n');
        for (keel::u32 c = 0u; c < tile.colCount; ++c) {
            if (c > 0u) csv.push_back(',');
            const keel::usize idx = keel::as<keel::usize>(r) * tile.colCount + c;
            if (tile.hasStrings) {
                if (idx < tile.stringValues.size()) {
                    csv.append(tile.stringValues[idx].as_ref());
                }
            } else if (idx < tile.realValues.size()) {
                csv.append(guikit::inspector::FormatInspectNumber(
                    tile.realValues[idx],
                    guikit::inspector::InspectNumberFormat::Compact,
                    8
                ).as_ref());
            }
        }
    }
    csv.push_back('\n');

    const keel::Error werr = keel::fs_write_file(
        destCsvPath,
        keel::ByteRef(reinterpret_cast<const keel::u8*>(csv.data()), csv.size())
    );
    if (!werr.is_ok()) {
        if (outError) *outError = keel::String::from("Failed to write CSV file to disk");
        return false;
    }
    return true;
}

void InspectorWorkbench::LoadRecentFiles() {
    m_recentFiles.clear();
    if (m_cfg.recentFilesStorePath.empty()) {
        return;
    }
    auto bytesRes = keel::fs_read_file(m_cfg.recentFilesStorePath.as_ref());
    if (!bytesRes) {
        return;
    }
    const keel::StringRef text(
        reinterpret_cast<const char*>(bytesRes.value().data()),
        bytesRes.value().size()
    );
    keel::usize pos = 0u;
    while (pos < text.size() && m_recentFiles.size() < 16u) {
        keel::usize eol = pos;
        while (eol < text.size() && text[eol] != '\n' && text[eol] != '\r') {
            ++eol;
        }
        const keel::StringRef line = text.substr(pos, eol - pos).trim();
        if (!line.empty()) {
            m_recentFiles.push_back(keel::String::from(line));
        }
        pos = eol + 1u;
    }
}

void InspectorWorkbench::SaveRecentFiles() const {
    if (!m_cfg.persistRecentFiles || m_cfg.recentFilesStorePath.empty()) {
        return;
    }
    keel::String out{};
    for (keel::usize i = 0u; i < m_recentFiles.size(); ++i) {
        out.append(m_recentFiles[i].as_ref());
        out.push_back('\n');
    }
    keel::discard(keel::fs_write_file(
        m_cfg.recentFilesStorePath.as_ref(),
        keel::ByteRef(reinterpret_cast<const keel::u8*>(out.data()), out.size())
    ));
}

void InspectorWorkbench::RecordRecentFile(keel::StringRef filePath) {
    if (filePath.empty()) {
        return;
    }
    for (keel::usize i = 0u; i < m_recentFiles.size(); ++i) {
        if (m_recentFiles[i].as_ref() == filePath) {
            m_recentFiles.erase(i);
            break;
        }
    }
    keel::Array<keel::String> next{};
    next.reserve(m_recentFiles.size() + 1u);
    next.push_back(keel::String::from(filePath));
    for (keel::usize i = 0u; i < m_recentFiles.size() && next.size() < 16u; ++i) {
        next.push_back(m_recentFiles[i].clone());
    }
    m_recentFiles = keel::move(next);
    SaveRecentFiles();
}

void InspectorWorkbench::ClearRecentFiles() {
    m_recentFiles.clear();
    SaveRecentFiles();
}

void InspectorWorkbench::SetDefaultOpenDirectory(keel::StringRef dir) {
    m_cfg.defaultOpenDirectory = keel::String::from(dir);
}

void InspectorWorkbench::SetRecentFilesStorePath(keel::StringRef storePath) {
    if (m_cfg.recentFilesStorePath.as_ref() == storePath) {
        return;
    }
    m_cfg.recentFilesStorePath = keel::String::from(storePath);
    if (m_cfg.persistRecentFiles && !m_cfg.recentFilesStorePath.empty()) {
        LoadRecentFiles();
    }
}

void InspectorWorkbench::TriggerOpenDialog(guikit::Context& ui, bool forComparePane) {
    guikit::FileDialogOptions dlg{};
    dlg.kind = forComparePane ? guikit::FileDialogKind::OpenFile : guikit::FileDialogKind::OpenFiles;
    dlg.title = forComparePane ? "Open Compare File" : "Open File(s) in Inspector";
    dlg.defaultPath = m_cfg.defaultOpenDirectory.as_ref();
    dlg.filters = keel::ArrayRef<guikit::FileDialogFilter>(kInspectorFileFilters, 2u);
    guikit::ShowFileDialogAsync(ui, dlg, [this, forComparePane](guikit::FileDialogResult res) {
        if (!res.accepted || res.paths.empty()) {
            return;
        }
        if (forComparePane) {
            OpenCompareFile(res.paths[0].as_ref());
        } else {
            for (keel::usize i = 0u; i < res.paths.size(); ++i) {
                OpenFile(res.paths[i].as_ref());
            }
        }
    });
}

void InspectorWorkbench::TriggerExportCsvDialog(guikit::Context& ui) {
    guikit::FileDialogFilter csvFilter[1] = {
        {.name = "CSV File (*.csv)", .pattern = "*.csv"}
    };
    guikit::FileDialogOptions dlg{};
    dlg.kind = guikit::FileDialogKind::SaveFile;
    dlg.title = "Export Active 2D Slice to CSV";
    dlg.defaultPath = m_cfg.defaultOpenDirectory.as_ref();
    dlg.defaultName = "slice_export.csv";
    dlg.filters = keel::ArrayRef<guikit::FileDialogFilter>(csvFilter, 1u);
    guikit::Context* uiPtr = &ui;
    guikit::ShowFileDialogAsync(ui, dlg, [this, uiPtr](guikit::FileDialogResult res) {
        if (res.accepted && !res.paths.empty()) {
            keel::String err{};
            if (ExportActiveSliceCsv(res.paths[0].as_ref(), 4096u, 512u, &err)) {
                keel::discard(guikit::ShowToast(*uiPtr, {
                    .title = "Exported CSV Slice",
                    .message = uiPtr->AllocString(res.paths[0].as_ref()),
                    .variant = guikit::UiVariant::Success,
                    .duration = 3.0f
                }));
            } else {
                keel::discard(guikit::ShowToast(*uiPtr, {
                    .title = "CSV Export Failed",
                    .message = uiPtr->AllocString(err.empty() ? keel::StringRef("Unable to export slice") : err.as_ref()),
                    .variant = guikit::UiVariant::Danger,
                    .duration = 4.0f
                }));
            }
        }
    });
}

void InspectorWorkbench::Render(guikit::Context& ui) {
    using namespace guikit;

    if (m_source.Pump()) {
        ui.InvalidateAll();
    }

    auto root = Column(ui, {.gap = 0.0f, .width = SizeMode::Stretch, .height = SizeMode::Stretch});
    keel::discard(root);

    // 1. Top Workbench Command Toolbar
    {
        auto tb = Toolbar(ui, {.style = ToolbarStyle::Header, .size = UiSize::Sm});
        if (tb.Action({
                .text = "Open File...",
                .icon = Icon::Folder(),
                .tooltip = "Open MAT, HDF5, WAV/FLAC/MP3, PNG/JPEG/TIFF, DICOM, or CSV/XLS"
            }).clicked) {
            TriggerOpenDialog(ui, false);
        }

        if (!m_tabs.empty()) {
            if (tb.Action({
                    .text = "Reload",
                    .icon = Icon::Refresh(),
                    .tooltip = "Reload active file from disk"
                }).clicked) {
                RefreshActive();
            }

            const auto& activeSnap = m_tabs[keel::as<keel::usize>(m_activeTab)].view->Snapshot();
            if (activeSnap.ok && activeSnap.CanViewAs(guikit::inspector::InspectViewMask::Tensor)) {
                if (tb.Action({
                        .text = "Export CSV...",
                        .icon = Icon::Download(),
                        .tooltip = "Export active 2D tensor/table slice to CSV"
                    }).clicked) {
                    TriggerExportCsvDialog(ui);
                }
            }

            tb.Separator();
            bool splitFlag = m_splitCompare;
            if (tb.Toggle(splitFlag, {
                    .text = "Split Compare",
                    .icon = Icon::PanelRight(),
                    .tooltip = "Compare two inspected files or datasets side-by-side"
                }).changed) {
                SetSplitCompare(splitFlag);
            }
            if (m_splitCompare) {
                if (tb.Action({
                        .text = "Compare Target...",
                        .icon = Icon::Folder(),
                        .tooltip = "Choose file for right-hand comparison pane"
                    }).clicked) {
                    TriggerOpenDialog(ui, true);
                }
            }
        }
    }

    // 2. Document Tab Strip (when 1+ files are open)
    if (!m_tabs.empty()) {
        keel::Array<TabItem> items{};
        items.reserve(m_tabs.size());
        for (keel::usize i = 0u; i < m_tabs.size(); ++i) {
            items.push_back(TabItem{
                .text = m_tabs[i].label.as_ref(),
                .tooltip = m_tabs[i].filePath.as_ref(),
                .closable = true
            });
        }
        const TabBarResponse tabRes = TabBar(
            ui,
            m_activeTab,
            items.as_ref(),
            TabBarOptions{.style = TabBarStyle::Card, .size = UiSize::Sm}
        );
        if (tabRes.closedIndex.has_value()) {
            CloseTab(tabRes.closedIndex.value());
        }
    }

    // 3. Welcome / Recent Files Empty Screen when no tabs are open
    if (m_tabs.empty() || m_activeTab < 0 || keel::as<keel::usize>(m_activeTab) >= m_tabs.size()) {
        auto center = Box(ui, {
            .direction = FlexDirection::Column,
            .gap = 16.0f,
            .padding = Padding::All(32.0f),
            .align = Alignment::Center,
            .justify = Justify::Center,
            .width = SizeMode::Stretch,
            .height = SizeMode::Stretch
        });
        keel::discard(center);

        Heading(ui, HeadingOptions{.label = "CMDeck Data & Media Inspector", .level = HeadingLevel::H2});
        Text(ui, "Standalone universal scientific inspector for MAT, HDF5, WAV/FLAC/MP3, PNG/JPEG/TIFF, DICOM (HU + Tags), and CSV/XLS.", {
            .role = TextRole::BodyMedium,
            .variant = UiVariant::Muted
        });

        if (Button(ui, "Open File...", {
                .icon = Icon::Folder(),
                .size = UiSize::Md,
                .style = ButtonStyle::Solid,
                .variant = UiVariant::Primary
            }).clicked) {
            TriggerOpenDialog(ui, false);
        }

        if (!m_recentFiles.empty()) {
            auto recentCard = Card(ui, {
                .gap = 6.0f,
                .padding = Padding::All(14.0f),
                .width = AxisSize::Fixed(560.0f)
            });
            keel::discard(recentCard);

            {
                auto hdr = Row(ui, {.align = Alignment::Center, .width = SizeMode::Stretch});
                keel::discard(hdr);
                Text(ui, "Recent Files", {.role = TextRole::TitleSmall});
                Spacer(ui);
                if (Button(ui, "Clear", {.size = UiSize::Xs, .style = ButtonStyle::Ghost}).clicked) {
                    ClearRecentFiles();
                }
            }

            keel::Optional<keel::String> toOpen{};
            for (keel::usize i = 0u; i < m_recentFiles.size() && i < 8u; ++i) {
                auto scope = ui.IdScope(keel::as<keel::u64>(i));
                keel::discard(scope);
                const keel::StringRef p = m_recentFiles[i].as_ref();
                const keel::StringRef base = keel::path_basename(p);
                if (Button(ui, base.empty() ? p : base, {
                        .icon = Icon::Folder(),
                        .align = Alignment::Start,
                        .tooltip = p,
                        .size = UiSize::Sm,
                        .width = SizeMode::Stretch,
                        .style = ButtonStyle::Ghost
                    }).clicked) {
                    toOpen = keel::String::from(p);
                }
            }
            if (toOpen.has_value()) {
                OpenFile(toOpen.value().as_ref());
            }
        }
        return;
    }

    // 4. Active Inspector Pane (or Side-by-Side Split Compare)
    auto& primaryView = *m_tabs[keel::as<keel::usize>(m_activeTab)].view;
    guikit::inspector::DataInspectorOptions paneOpts{};
    paneOpts.showTitleBar = true;
    paneOpts.width = SizeMode::Stretch;
    paneOpts.height = SizeMode::Stretch;

    if (!m_splitCompare) {
        primaryView.Render(ui, m_source, paneOpts);
        return;
    }

    auto split = SplitView(ui, m_splitRatio, {
        .orientation = Orientation::Horizontal,
        .minRatio = 0.20f,
        .maxRatio = 0.80f,
        .width = SizeMode::Stretch,
        .height = SizeMode::Stretch
    });
    {
        auto left = split.First();
        keel::discard(left);
        auto scope = ui.IdScope("primary_pane");
        keel::discard(scope);
        primaryView.Render(ui, m_source, paneOpts);
    }
    {
        auto right = split.Second();
        keel::discard(right);
        auto scope = ui.IdScope("compare_pane");
        keel::discard(scope);
        m_compareView.Render(ui, m_source, paneOpts);
    }
}

} // namespace cmdeck::inspector

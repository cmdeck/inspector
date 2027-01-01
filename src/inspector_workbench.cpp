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

guikit::inspector::DataInspector* InspectorWorkbench::ActiveInspector() noexcept {
    if (m_activeTab >= 0 && keel::as<keel::usize>(m_activeTab) < m_tabs.size()) {
        return m_tabs[keel::as<keel::usize>(m_activeTab)].view.get();
    }
    return nullptr;
}

const guikit::inspector::DataInspector* InspectorWorkbench::ActiveInspector() const noexcept {
    if (m_activeTab >= 0 && keel::as<keel::usize>(m_activeTab) < m_tabs.size()) {
        return m_tabs[keel::as<keel::usize>(m_activeTab)].view.get();
    }
    return nullptr;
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
}

void InspectorWorkbench::RefreshActive() {
    const keel::StringRef activePath = ActiveFilePath();
    if (!activePath.empty()) {
        m_source.InvalidateFile(activePath);
    }
}

bool InspectorWorkbench::ExportActiveSliceCsv(
    keel::StringRef destCsvPath,
    keel::u32 maxRows,
    keel::u32 maxCols,
    keel::String* outError
) {
    auto* activeView = ActiveInspector();
    if (activeView == nullptr) {
        if (outError) *outError = keel::String::from("No active document tab");
        return false;
    }
    return activeView->ExportDelimitedSlice(m_source, destCsvPath, ',', maxRows, maxCols, outError);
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

void InspectorWorkbench::TriggerOpenDialog(guikit::Context& ui) {
    guikit::FileDialogOptions dlg{};
    dlg.kind = guikit::FileDialogKind::OpenFiles;
    dlg.title = "Open File(s) in Inspector";
    dlg.defaultPath = m_cfg.defaultOpenDirectory.as_ref();
    dlg.filters = keel::ArrayRef<guikit::FileDialogFilter>(kInspectorFileFilters, 2u);
    guikit::ShowFileDialogAsync(ui, dlg, [this](guikit::FileDialogResult res) {
        if (!res.accepted || res.paths.empty()) {
            return;
        }
        for (keel::usize i = 0u; i < res.paths.size(); ++i) {
            OpenFile(res.paths[i].as_ref());
        }
    });
}

void InspectorWorkbench::TriggerSaveAsDialog(guikit::Context& ui) {
    auto* activeView = ActiveInspector();
    if (activeView == nullptr || !activeView->HasTarget()) {
        return;
    }
    const keel::StringRef curPath = ActiveFilePath();
    const keel::StringRef defDir = !m_cfg.defaultOpenDirectory.empty()
        ? m_cfg.defaultOpenDirectory.as_ref()
        : keel::path_dirname(curPath);
    const keel::StringRef defName = !activeView->Path().empty() &&
                                    activeView->Path().back().kind == guikit::inspector::InspectStepKind::Child
        ? activeView->Path().back().name.as_ref()
        : keel::path_basename(curPath);

    guikit::FileDialogFilter allFilter[1] = {
        {.name = "All Files (*.*)", .pattern = "*.*"}
    };
    guikit::FileDialogOptions dlg{};
    dlg.kind = guikit::FileDialogKind::SaveFile;
    dlg.title = "Save Copy As";
    dlg.defaultPath = defDir;
    dlg.defaultName = defName;
    dlg.filters = keel::ArrayRef<guikit::FileDialogFilter>(allFilter, 1u);

    guikit::Context* uiPtr = &ui;
    const keel::i32 tabSnapshot = m_activeTab;
    guikit::ShowFileDialogAsync(ui, dlg, [this, uiPtr, tabSnapshot](guikit::FileDialogResult res) {
        if (!res.accepted || res.paths.empty()) {
            return;
        }
        if (tabSnapshot < 0 || keel::as<keel::usize>(tabSnapshot) >= m_tabs.size()) {
            return;
        }
        auto& targetInsp = *m_tabs[keel::as<keel::usize>(tabSnapshot)].view;
        keel::String err{};
        if (targetInsp.SaveCopyAs(m_source, res.paths[0].as_ref(), &err)) {
            keel::discard(guikit::ShowToast(*uiPtr, {
                .title = "Saved Copy",
                .message = uiPtr->AllocString(res.paths[0].as_ref()),
                .variant = guikit::UiVariant::Success,
                .duration = 3.0f
            }));
        } else {
            keel::discard(guikit::ShowToast(*uiPtr, {
                .title = "Save As Failed",
                .message = uiPtr->AllocString(err.empty() ? keel::StringRef("Unable to save file") : err.as_ref()),
                .variant = guikit::UiVariant::Danger,
                .duration = 4.0f
            }));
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

    guikit::inspector::DataInspector* activeView = ActiveInspector();
    guikit::inspector::DataInspectorOptions paneOpts{};
    paneOpts.showNavigationBar = false;
    paneOpts.showExtractButton = false;
    paneOpts.width = SizeMode::Stretch;
    paneOpts.height = SizeMode::Stretch;
    if (activeView != nullptr) {
        activeView->SyncSnapshot(ui, m_source);
        const keel::usize activeIdx = keel::as<keel::usize>(m_activeTab);
        paneOpts.onClose = [this, activeIdx]() {
            CloseTab(activeIdx);
        };
    }

    // 1. Unified Top IDE Bar: MenuBar (File / View / Export) + Inline Navigation Controls
    bool pendingCloseActiveTab = false;
    bool pendingCloseAllTabs = false;
    keel::Optional<keel::String> pendingOpenRecent{};
    {
        auto tb = Toolbar(ui, {
            .style = ToolbarStyle::Header,
            .overflow = ToolbarOverflow::Clip,
            .size = UiSize::Sm
        });
        {
            auto mb = MenuBar(ui, {
                .overflow = MenuBarOverflow::Clip,
                .size = UiSize::Sm
            });

            if (auto fileMenu = mb.Menu("File")) {
                if (fileMenu.Item("Open File...", {.action = KeyAction::Open, .icon = Icon::Folder()}).clicked) {
                    TriggerOpenDialog(ui);
                }
                if (auto recentMenu = fileMenu.SubMenu("Open Recent", {.disabled = m_recentFiles.empty()})) {
                    for (keel::usize i = 0u; i < m_recentFiles.size() && i < 12u; ++i) {
                        const keel::StringRef p = m_recentFiles[i].as_ref();
                        const keel::StringRef base = keel::path_basename(p);
                        if (recentMenu.Item(base.empty() ? p : base).clicked) {
                            pendingOpenRecent = keel::String::from(p);
                        }
                    }
                    recentMenu.Separator();
                    if (recentMenu.Item("Clear Recent Files").clicked) {
                        ClearRecentFiles();
                    }
                }

                fileMenu.Separator();

                if (fileMenu.Item("Save", {
                        .action = KeyAction::Save,
                        .icon = Icon::Save(),
                        .disabled = (activeView == nullptr || !activeView->IsDirty())
                    }).clicked) {
                    if (activeView != nullptr) {
                        if (activeView->SaveDirtyChanges(m_source)) {
                            keel::discard(ShowToast(ui, {
                                .title = "Saved Changes",
                                .message = ui.AllocString(ActiveFilePath()),
                                .variant = UiVariant::Success,
                                .duration = 2.5f
                            }));
                        } else {
                            const keel::StringRef saveErr = activeView->TextSession().SaveError();
                            keel::discard(ShowToast(ui, {
                                .title = "Save Failed",
                                .message = ui.AllocString(saveErr.empty() ? keel::StringRef("Unable to save changes") : saveErr),
                                .variant = UiVariant::Danger,
                                .duration = 4.0f
                            }));
                        }
                    }
                }

                if (fileMenu.Item("Save As...", {
                        .action = KeyAction::SaveAs,
                        .disabled = (activeView == nullptr || !activeView->HasTarget())
                    }).clicked) {
                    TriggerSaveAsDialog(ui);
                }

                if (fileMenu.Item("Reload", {
                        .chord = KeyChord(Key::F5),
                        .icon = Icon::Refresh(),
                        .disabled = (activeView == nullptr)
                    }).clicked) {
                    RefreshActive();
                }

                fileMenu.Separator();

                if (fileMenu.Item("Close Tab", {
                        .action = KeyAction::CloseTab,
                        .icon = Icon::Close(),
                        .disabled = (activeView == nullptr)
                    }).clicked) {
                    pendingCloseActiveTab = true;
                }
                if (fileMenu.Item("Close All Tabs", {.disabled = m_tabs.empty()}).clicked) {
                    pendingCloseAllTabs = true;
                }
            }

            if (auto viewMenu = mb.Menu("View", {.disabled = (activeView == nullptr)})) {
                if (activeView != nullptr) {
                    activeView->RenderViewMenuItems(viewMenu, ui);
                }
            }

            if (auto exportMenu = mb.Menu("Export", {.disabled = (activeView == nullptr)})) {
                if (activeView != nullptr) {
                    activeView->RenderExportMenuItems(exportMenu, ui, m_source, m_cfg.defaultOpenDirectory.as_ref());
                }
            }
        }

        if (activeView != nullptr) {
            tb.Separator();
            activeView->RenderNavigationControls(ui, m_source, paneOpts);
        }
    }

    if (pendingOpenRecent.has_value()) {
        OpenFile(pendingOpenRecent.value().as_ref());
    }
    if (pendingCloseAllTabs) {
        CloseAllTabs();
    } else if (pendingCloseActiveTab && activeView != nullptr) {
        if (activeView->RequestClose()) {
            CloseTab(keel::as<keel::usize>(m_activeTab));
        }
    }

    // 2. Document Tab Strip (when 1+ files are open)
    if (!m_tabs.empty()) {
        keel::Array<TabItem> items{};
        items.reserve(m_tabs.size());
        for (keel::usize i = 0u; i < m_tabs.size(); ++i) {
            const bool dirty = (m_tabs[i].view && m_tabs[i].view->IsDirty());
            const keel::StringRef lbl = dirty
                ? ui.Format("{} *", m_tabs[i].label.as_ref())
                : m_tabs[i].label.as_ref();
            items.push_back(TabItem{
                .text = lbl,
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
            const keel::usize closeIdx = tabRes.closedIndex.value();
            if (closeIdx < m_tabs.size()) {
                if (!m_tabs[closeIdx].view || m_tabs[closeIdx].view->RequestClose()) {
                    CloseTab(closeIdx);
                } else {
                    m_activeTab = keel::as<keel::i32>(closeIdx);
                }
            }
        }
    }

    // 3. Welcome / Recent Files Empty Screen when no tabs are open
    activeView = ActiveInspector();
    if (activeView == nullptr) {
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
        Text(ui, "Standalone universal scientific inspector for MAT, FIG, HDF5, Archives, JSON/XML, WAV/FLAC/MP3, PNG/JPEG/TIFF, DICOM, and CSV/XLS.", {
            .role = TextRole::BodyMedium,
            .variant = UiVariant::Muted
        });

        if (Button(ui, "Open File...", {
                .icon = Icon::Folder(),
                .size = UiSize::Md,
                .style = ButtonStyle::Solid,
                .variant = UiVariant::Primary
            }).clicked) {
            TriggerOpenDialog(ui);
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

    // 4. Active Inspector Pane
    const keel::usize activeIdx = keel::as<keel::usize>(m_activeTab);
    paneOpts.onClose = [this, activeIdx]() {
        CloseTab(activeIdx);
    };
    activeView->Render(ui, m_source, paneOpts);
}

} // namespace cmdeck::inspector

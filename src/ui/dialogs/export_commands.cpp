#include "ui/dialogs/export_commands.h"

#include "core/localization.h"
#include "core/trim_whitespace.h"
#include "core/ui_notify.h"
#include "resources/app_resource.h"
#include "ui/dialogs/export_dialog.h"

#include <algorithm>
#include <optional>

namespace export_commands {
namespace {

bool CanStartExportCommand(HWND hWnd, UINT id, bool hasPdf, bool hasNote) {
    const bool needPdf =
        (id == ID_FILE_EXPORT_PDF || id == ID_FILE_EXPORT_PDF_QUICK ||
         id == ID_FILE_EXPORT_PDF_PAGES || id == ID_FILE_EXPORT_PNG_PAGE);
    const bool needNote =
        (id == ID_FILE_EXPORT_NOTE_TEXT_QUICK || id == ID_FILE_EXPORT_NOTE_MARKDOWN_QUICK ||
         id == ID_FILE_EXPORT_NOTE_HTML_QUICK || id == ID_FILE_EXPORT_NOTE_TEXT || id == ID_FILE_EXPORT_NOTE_MARKUP ||
         id == ID_FILE_EXPORT_NOTE_HTML);
    if (needPdf && !hasPdf) {
        ShowSoftNotice(hWnd, localization::Text(L"workspace.file_ops.no_pdf"), SoftNoticeKind::Warning);
        return false;
    }
    if (needNote && !hasNote) {
        ShowSoftNotice(hWnd, localization::Text(L"workspace.file_ops.no_note"), SoftNoticeKind::Warning);
        return false;
    }
    return true;
}

std::optional<ExportDialogResult> BuildQuickRequest(
    UINT id, const WorkspaceConfig& config, const std::vector<PageCache>& pages) {
    switch (id) {
    case ID_FILE_EXPORT_PDF_QUICK: {
        ExportDialogResult result{};
        result.kind = ExportDialogKind::PdfAll;
        // Snapshot only the live document's temporary angles, never persist them in settings.
        for (size_t page = 0; page < pages.size(); ++page) {
            file_output::PdfPageSpec spec{static_cast<int>(page), true};
            spec.rotation = config.quickPdfKeepPageRotation ? pages[page].viewRotation : 0;
            result.pages.push_back(spec);
        }
        result.standardTextAnnots = config.quickPdfStandardTextAnnots;
        result.embedEditableData = config.quickPdfEmbedEditableData;
        result.matchPdfPaneTextLayout = config.quickPdfMatchPdfPaneTextLayout;
        result.textColor.mode = static_cast<pdf_annotation_export::TextColorMode>(config.quickPdfTextColorMode);
        result.textColor.background = config.quickPdfTextColorBackground;
        result.pdfScale = static_cast<double>(std::clamp(config.quickPdfScalePercent, 13, 800)) / 100.0;
        return result;
    }
    case ID_FILE_EXPORT_NOTE_TEXT_QUICK: {
        ExportDialogResult result{};
        result.kind = ExportDialogKind::NoteText;
        result.textOptions.mathMode = config.quickNoteMathPlaceholder
                                          ? file_output::MathMode::Placeholder
                                          : file_output::MathMode::Raw;
        if (config.quickNoteMathPlaceholder) {
            std::wstring placeholder = TrimWhitespace(config.quickNoteMathPlaceholderText);
            if (placeholder.empty()) placeholder = L"[math]";
            result.textOptions.mathPlaceholder = WideToUTF8(placeholder);
        }
        result.textOptions.markupMode = config.quickNoteStripMarkup
                                            ? file_output::MarkupMode::Simplified
                                            : file_output::MarkupMode::Raw;
        result.textOptions.includeCommentLines = config.quickNoteIncludeComments;
        return result;
    }
    case ID_FILE_EXPORT_NOTE_MARKDOWN_QUICK: {
        ExportDialogResult result{};
        result.kind = ExportDialogKind::NoteMarkup;
        result.noteMarkupOptions.format = file_output::NoteMarkupExportOptions::Format::Markdown;
        result.noteMarkupOptions.mathMode = file_output::NoteMarkupExportOptions::MathMode::Format;
        result.noteMarkupOptions.includeCommentLines = true;
        result.noteMarkupOptions.includeTitleHeading = false;
        result.noteMarkupOptions.shiftHeadingLevels = true;
        return result;
    }
    case ID_FILE_EXPORT_NOTE_HTML_QUICK: {
        ExportDialogResult result{};
        result.kind = ExportDialogKind::NoteMarkup;
        result.noteMarkupOptions.format = file_output::NoteMarkupExportOptions::Format::Html;
        result.noteMarkupOptions.mathMode = file_output::NoteMarkupExportOptions::MathMode::Format;
        result.noteMarkupOptions.includeCommentLines = true;
        result.noteMarkupOptions.includeTitleHeading = true;
        result.noteMarkupOptions.shiftHeadingLevels = true;
        return result;
    }
    default:
        return std::nullopt;
    }
}

std::optional<ExportDialogKind> DialogPreset(UINT id) {
    switch (id) {
    case ID_FILE_EXPORT_PDF:
    case ID_FILE_EXPORT_COMBINED:
        return ExportDialogKind::PdfAll;
    case ID_FILE_EXPORT_PDF_PAGES:
        return ExportDialogKind::PdfPages;
    case ID_FILE_EXPORT_PNG_PAGE:
        return ExportDialogKind::PdfPng;
    case ID_FILE_EXPORT_NOTE_TEXT:
        return ExportDialogKind::NoteText;
    case ID_FILE_EXPORT_NOTE_MARKUP:
    case ID_FILE_EXPORT_NOTE_HTML:
        return ExportDialogKind::NoteMarkup;
    default:
        return std::nullopt;
    }
}

} // namespace

bool Run(HWND owner, UINT id, const WorkspaceConfig& config,
         const std::vector<PageCache>& pages, bool hasPdf, bool hasNote) {
    if (!CanStartExportCommand(owner, id, hasPdf, hasNote)) return false;
    if (const auto request = BuildQuickRequest(id, config, pages)) {
        ExecuteUnifiedExports(owner, {*request});
        return false;
    }

    const auto preset = DialogPreset(id);
    if (!preset) return false;
    std::vector<ExportDialogResult> dialogResults;
    if (ShowUnifiedExportDialog(owner, *preset, dialogResults)) ExecuteUnifiedExports(owner, dialogResults);
    return true;
}

} // namespace export_commands

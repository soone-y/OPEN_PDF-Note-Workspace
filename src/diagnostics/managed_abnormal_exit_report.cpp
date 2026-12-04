#include "diagnostics/managed_abnormal_exit_report.h"

#include "core/localization.h"
#include "core/workspace_layout.h"
#include "file_output/file_output.h"
#include "workspace/navigation_paths.h"

#include <algorithm>
#include <sstream>

namespace managed_abnormal_exit {
namespace {

std::wstring StagePreservationLabel(const StagePreservation& result, bool english) {
    if (!result.hadDirtyState) return english ? L"already clean" : L"もともと未保存なし";
    return localization::Text(result.succeeded ? L"main.ui.b3d16374d4ce" : L"main.ui.e5309a032455");
}

bool ManagedAbnormalExitTextContains(const std::wstring& text, const wchar_t* token) {
    if (text.empty() || !token || *token == L'\0') return false;
    const std::wstring textLower = ToLowerAscii(text);
    const std::wstring tokenLower = ToLowerAscii(token);
    return textLower.find(tokenLower) != std::wstring::npos;
}

bool ManagedAbnormalExitTriggerContains(const Report& report, const wchar_t* token) {
    return ManagedAbnormalExitTextContains(report.triggerTitle, token) ||
           ManagedAbnormalExitTextContains(report.triggerMessage, token);
}

void AppendManagedAbnormalExitPathBlock(std::wstringstream& ss,
                                               const std::wstring& label,
                                               const std::wstring& path,
                                               const std::wstring& emptyLabel) {
    ss << label << L":\n";
    ss << L"  " << (path.empty() ? emptyLabel : path) << L"\n";
}

void AppendManagedAbnormalExitStagePaths(std::wstringstream& ss, const Report& report) {
    const auto& entries = report.stageEntries;
    if (entries.empty()) {
        ss << (localization::Text(L"main.ui.febb29819077").c_str());
        return;
    }

    if (report.english) {
        ss << L"Stage diff files: " << entries.size() << L"\n";
    } else {
        ss << L"stage 差分ファイル: " << entries.size() << L" 件\n";
    }

    const size_t limit = std::min<size_t>(entries.size(), 8);
    for (size_t i = 0; i < limit; ++i) {
        const auto& entry = entries[i];
        const bool isNote = entry.kind == file_output::StagedDiffKind::Note;
        if (report.english) {
            ss << L"[" << (i + 1) << L"] "
               << (isNote ? L"Note" : L"Annotations")
               << (entry.isLatest ? L" (latest)" : L" (old)") << L"\n";
            ss << L"  Original: " << (entry.targetPath.empty() ? L"(unknown)" : entry.targetPath) << L"\n";
            ss << L"  Stage: " << (entry.stagePath.empty() ? L"(unknown)" : entry.stagePath.wstring()) << L"\n";
            if (!entry.destPath.empty() && entry.destPath.wstring() != entry.targetPath) {
                ss << L"  Integrate to: " << entry.destPath.wstring() << L"\n";
            }
        } else {
            ss << L"[" << (i + 1) << L"] "
               << (isNote ? L"ノート" : L"注釈")
               << (entry.isLatest ? L" (最新)" : L" (旧)") << L"\n";
            ss << L"  原本: " << (entry.targetPath.empty() ? L"(不明)" : entry.targetPath) << L"\n";
            ss << L"  stage: " << (entry.stagePath.empty() ? L"(不明)" : entry.stagePath.wstring()) << L"\n";
            if (!entry.destPath.empty() && entry.destPath.wstring() != entry.targetPath) {
                ss << L"  統合先: " << entry.destPath.wstring() << L"\n";
            }
        }
    }
    if (entries.size() > limit) {
        if (report.english) {
            ss << L"... and " << (entries.size() - limit) << L" more stage diffs.\n";
        } else {
            ss << L"... ほか " << (entries.size() - limit) << L" 件の stage 差分があります。\n";
        }
    }
}

void AppendManagedAbnormalExitCauseSummary(std::wstringstream& ss, const Report& report) {
    if (ManagedAbnormalExitTriggerContains(report, L"note persistence record was not found")) {
        if (report.english) {
            ss << L"Predicted cause:\n";
            ss << L"The internal persistence record for the current note may be missing.\n";
            ss << L"This can prevent the app from matching the current note to its durable save history.\n";
            ss << L"As a result, the same warning may repeat during save or stage preservation.\n";
            ss << L"To avoid touching original files in an inconsistent state, the app preserved unsaved edits to stage and then closed.\n";
        } else {
            ss << L"予測される原因:\n";
            ss << L"現在のノートについて、保存履歴を追跡する内部記録が見つからない可能性があります。\n";
            ss << L"そのため、このノートを既存の保存履歴と正しく結び付けられず、保存や stage 退避のたびに同じ警告が再発した可能性があります。\n";
            ss << L"原本を不整合な状態で触らないため、未保存分を stage に退避してから終了しました。\n";
        }
        return;
    }

    if (ManagedAbnormalExitTriggerContains(report, L"stage") &&
        (ManagedAbnormalExitTriggerContains(report, L"failed") || ManagedAbnormalExitTriggerContains(report, L"失敗"))) {
        if (report.english) {
            ss << L"Predicted cause:\n";
            ss << L"A stage save or stage integration problem was reported.\n";
            ss << L"If the app kept running, repeated warnings or partial cleanup could have made the state harder to understand.\n";
            ss << L"The app therefore closed through the abnormal-exit path after preserving what it could without overwriting originals.\n";
        } else {
            ss << L"予測される原因:\n";
            ss << L"stage への保存または stage の統合で問題が発生した可能性があります。\n";
            ss << L"このまま動かし続けると、警告の再発や状態の把握しづらさにつながるおそれがあるため、原本を上書きせずに異常終了経路へ入りました。\n";
        }
        return;
    }

    if (report.english) {
        ss << L"Predicted cause:\n";
        ss << L"A warning or error dialog indicated that the current editing state was no longer safe to continue normally.\n";
        ss << L"To avoid data loss or writing inconsistent content to original files, the app preserved unsaved edits to stage and then closed.\n";
    } else {
        ss << L"予測される原因:\n";
        ss << L"警告またはエラーにより、このまま通常動作を続けるのが安全ではない状態になったと判断しました。\n";
        ss << L"データ消失や不整合な上書きを避けるため、未保存分を stage に退避してから終了しました。\n";
    }
}

} // namespace

std::wstring BuildReport(const Report& report) {
    std::wstringstream ss;
    const auto managedRoot = workspace_layout::Root(std::filesystem::path(report.workspace));
    if (report.english) {
        ss << L"This app performed a managed abnormal exit.\n";
        ss << L"The main window has already been closed.\n\n";
        AppendManagedAbnormalExitCauseSummary(ss, report);
        ss << L"\nStage preservation:\n";
        ss << L"- Note: " << StagePreservationLabel(report.note, report.english) << L"\n";
        ss << L"- Annotations: " << StagePreservationLabel(report.annotations, report.english) << L"\n";
        ss << L"- Staged diffs present: " << (report.hasStagedDiffs ? L"yes" : L"no") << L"\n";
        ss << L"\nWhere your files are:\n";
        AppendManagedAbnormalExitPathBlock(ss, L"Workspace", report.workspace, L"(none)");
        AppendManagedAbnormalExitPathBlock(ss, L"Current note original", report.notePath, L"(none)");
        AppendManagedAbnormalExitPathBlock(ss, L"Current PDF original", report.pdfPath, L"(none)");
        AppendManagedAbnormalExitPathBlock(
            ss,
            L"Management folder (__pdf_note_workspace__)",
            managedRoot.wstring(),
            L"(not created)");
        AppendManagedAbnormalExitStagePaths(ss, report);
        ss << L"\nOriginal files were not overwritten by this abnormal-exit path.\n\n";
        ss << L"Trigger dialog:\n";
        ss << L"Title: "
           << (report.triggerTitle.empty() ? L"(untitled)" : report.triggerTitle) << L"\n";
        ss << L"Message:\n";
        ss << L"  "
           << (report.triggerMessage.empty() ? L"(no message)" : report.triggerMessage);
    } else {
        ss << L"管理された異常終了を実行しました。\n";
        ss << L"メインウィンドウはすでに終了しています。\n\n";
        AppendManagedAbnormalExitCauseSummary(ss, report);
        ss << L"\nstage 保持状況:\n";
        ss << L"- ノート: " << StagePreservationLabel(report.note, report.english) << L"\n";
        ss << L"- 注釈: " << StagePreservationLabel(report.annotations, report.english) << L"\n";
        ss << L"- stage 差分あり: " << (report.hasStagedDiffs ? L"はい" : L"いいえ") << L"\n";
        ss << L"\n関連パスと退避先:\n";
        AppendManagedAbnormalExitPathBlock(ss, L"ワークスペース", report.workspace, L"(なし)");
        AppendManagedAbnormalExitPathBlock(ss, L"現在のノート原本", report.notePath, L"(なし)");
        AppendManagedAbnormalExitPathBlock(ss, L"現在の PDF 原本", report.pdfPath, L"(なし)");
        AppendManagedAbnormalExitPathBlock(
            ss,
            L"管理フォルダー (__pdf_note_workspace__)",
            managedRoot.wstring(),
            L"(未作成)");
        AppendManagedAbnormalExitStagePaths(ss, report);
        ss << L"\nこの異常終了経路では原本ファイルを上書きしていません。\n\n";
        ss << L"きっかけになったダイアログ:\n";
        ss << L"タイトル: "
           << (report.triggerTitle.empty() ? L"(無題)" : report.triggerTitle) << L"\n";
        ss << L"本文:\n";
        ss << L"  "
           << (report.triggerMessage.empty() ? L"(メッセージなし)" : report.triggerMessage);
    }
    return ss.str();
}

} // namespace managed_abnormal_exit

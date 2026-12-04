#pragma once
#include "core/ui_automation_build.h"
struct BlankPdfSpec {
    double widthPt = 595.0;
    double heightPt = 842.0;
    int pageCount = 1;
};

struct ImportBatchStats {
    int imported = 0;
    int skipped = 0;
    int failed = 0;
    bool canceled = false;
    std::vector<std::wstring> failures;
};

#include <windows.h>
#include <atomic>
#include "diagnostics/write_checks.h"
#include <string>
#include <vector>
#include <optional>
#include <filesystem>
#include <unordered_set>

void ShowNewLectureDialog(HWND owner);
bool CreateLectureFolder(const std::wstring& baseName, std::wstring& outPath);
std::wstring TodayDateForName();
void PushUniqueSuggestion(std::vector<std::wstring>& suggestions, const std::wstring& value);
std::wstring ToJapaneseNumeralForName(int value);
std::vector<std::wstring> NewSessionNameSuggestions();
void ShowNewSessionDialog(HWND owner);
std::filesystem::path ExeDirPath();
void AddTempExternalLectures(HWND owner, const std::vector<std::wstring>& lectureDirs);
[[nodiscard]] bool HasActiveTempPathAddition();
void PollTempPathAddition(HWND owner);
void CancelTempPathAddition(bool closeAfter = false);
void ShutdownTempPathAdditions(); // bootstrap only, before releasing workspace ownership
std::optional<std::wstring> PickWorkspaceFolder(HWND parent);
bool IsSupportedNewNoteExtension(const std::wstring& ext);
std::wstring DefaultNewNoteStem();
bool ValidateNewNoteFileName(HWND owner, const std::wstring& name);
bool TryCreateEmptyNoteFile(const std::filesystem::path& target, DWORD* outError);
void CreateNewNoteWithExtensionInSession(HWND hWnd, const std::wstring& extension);
void CreateNewClroInSession(HWND hWnd);
std::filesystem::path CurrentNoteDirectory();
std::wstring DefaultBlankPdfFileName();
std::filesystem::path CurrentPdfDirectory();
bool SessionFilesUseRootDirectory();
std::filesystem::path NoteDirectoryForSession(const std::filesystem::path& sessionRoot);
std::filesystem::path PdfDirectoryForSession(const std::filesystem::path& sessionRoot);
void CreateBlankPdfInCurrentSession(HWND hWnd);
std::vector<std::wstring> NewNoteNameSuggestions(const std::wstring& ext);
bool ShowNewNoteButtonContextMenu(HWND hWnd, LPARAM lParam);
bool IsUnsupportedImportSourcePath(const std::filesystem::path& path);
bool IsOfficeImportSourcePath(const std::filesystem::path& path);
void CleanupImportTempFile(HANDLE* handle, const std::filesystem::path& tmp);
bool IsWorkspaceReservedImportDirectoryName(const std::filesystem::path& path);
[[nodiscard]] bool ImportDroppedDirectories(HWND hWnd, const std::vector<std::wstring>& paths, bool asLecture);
bool ImportDirectoryAsLecture(HWND hWnd);
bool ImportDirectoryAsSession(HWND hWnd);
bool ValidateImportPdfFile(const std::filesystem::path& pdfPath, std::wstring* outErr);
bool IsSameImportPath(const std::filesystem::path& lhs, const std::filesystem::path& rhs);
bool IsCurrentOpenImportDestination(const std::filesystem::path& dest);
std::wstring FileUrlFromLocalPath(const std::filesystem::path& path);
bool IsUsableLibreOfficeSofficeCandidate(const std::filesystem::path& cand);
std::filesystem::path FindLibreOfficeSoffice();
bool HasOfficeConversionFeature();
// Dedicated diagnostic: built-in text DOCX only, no user input/output overwrite.
// On failure keep the generated work area and return it for recovery/details.
[[nodiscard]] bool RunOfficeConversionCheck(const std::filesystem::path& workRoot, std::atomic_bool& cancel,
    std::filesystem::path& retained, DWORD& error, write_checks::Step& step);
bool CreateOfficeImportTempMarker(const std::filesystem::path& dir);
bool HasOfficeImportTempMarker(const std::filesystem::path& dir);
std::filesystem::path MakeOfficeImportTempRoot(const std::filesystem::path& root, std::wstring* outErr);
std::filesystem::path MakeUniqueOfficeImportTempDir(const std::filesystem::path& root, std::wstring* outErr);
void RemoveOfficeImportTempDirBestEffort(const std::filesystem::path& dir, const std::filesystem::path& allowedRoot);
bool IsOfficeConversionWaitDispatchMessage(const MSG& msg);
void PumpOfficeConversionWaitMessages();
void ShowImportBatchResult(HWND hWnd, const ImportBatchStats& stats, size_t selectedCount);
std::filesystem::path OfficeConversionInitialDirectory();
bool ConvertOfficeFilesToCurrentSession(HWND hWnd);
bool ConvertOfficeFileToCurrentSession(HWND hWnd, const std::filesystem::path& src);
bool ConvertMissingOfficeFilesUnderDirectory(HWND hWnd, const std::filesystem::path& directoryRoot);
// Called only by the UI thread.  Conversion work is performed by background
// owned workers and this consumes only their completed, joined results.
void HandleOfficeConversionWorkerCompletion(HWND hWnd, LPARAM result);
// Cancellation is safe during a normal close and WM_ENDSESSION.  It terminates
// the Job Object, which includes LibreOffice children as well as soffice.com.
void CancelOfficeConversionJobsForExit();
void PollOfficeConversionJobs(HWND owner);
void ShutdownOfficeConversionJobs();
#if PDF_NOTE_ENABLE_UI_AUTOMATION
[[nodiscard]] bool RunOfficeWorkerFaultTests(HWND owner, std::wstring* error);
#endif
bool HasActiveOfficeConversionJobs();
bool ImportDroppedFilesToCurrentSession(HWND hWnd, const std::vector<std::wstring>& paths);
bool ImportFileToCurrentSession(HWND hWnd);
std::vector<std::wstring> PickFoldersWithInitial(HWND parent, const std::filesystem::path& initialDir, const std::wstring& title,
                                               const std::wstring& confirmLabel = {});
std::optional<std::wstring> PickFolderWithInitial(HWND parent, const std::filesystem::path& initialDir, const std::wstring& title,
                                                const std::wstring& confirmLabel = {});

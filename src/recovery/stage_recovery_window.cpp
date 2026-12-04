#include "core/document_source_protection.h"
#include "core/localization.h"
#include "core/text_encoding.h"
#include "core/ui_notify.h"
#include "core/ui_prompts.h"
#include "pdf_view/pdf_view.h"
#include "recovery/annotation_transfer.h"
#include "recovery/recovery_visual.h"
#include "recovery/stage_recovery.h"
#include "ui/noop_nav_guard.h"
#include "ui/window_corners.h"
#include "ui/window_dpi.h"
#include "workspace/workspace_write_lock.h"
#include <commctrl.h>
#include <commdlg.h>
#include <memory>
#include <richedit.h>
#include <windowsx.h>

namespace recovery {
namespace {
enum {
  Sources = 7101,
  FinalList,
  NoteEditor,
  SourceDetail,
  Save,
  SaveAs,
  Defer,
  ChoosePdf,
  Undo,
  Redo,
  Partial,
  ApplySource,
  TargetPicker,
  LabelPicker,
  AddText
};
constexpr wchar_t viewClass[] = L"PdfStageRecoveryView";
struct TreeEntry {
  ReviewItem item;
  HTREEITEM handle;
};
struct WindowState {
  Review &review;
  Candidate candidate;
  size_t &targetIndex;
  HWND view = nullptr, tree = nullptr, list = nullptr, editor = nullptr,
       detail = nullptr, target = nullptr, label = nullptr, overview = nullptr;
  HWND sourceTitle = nullptr, previewTitle = nullptr, finalTitle = nullptr,
       actionsTitle = nullptr, detailTitle = nullptr, status = nullptr;
  std::vector<std::vector<Annotation>> undo, redo;
  std::vector<TreeEntry> items;
  std::optional<ReviewItem> drag;
  std::unique_ptr<DocumentOpenLockCandidate> selectedPdfLock;
  ReviewExit result = ReviewExit::Failed;
  bool updating = false, done = false, closing = false;
  bool noteReady = true, pdfReady = false, placingText = false;
  bool originalPdfExists = false;
};
WindowState *ui = nullptr;
constexpr int kReviewBannerHeight = 80;
void PaintReviewBand(HWND window);
void RefreshActions();
std::vector<recovery_visual::Node> ReviewNodes();
int Px(int dip) { return MulDiv(dip, ::ui::WindowDpi(ui->view), 96); }
void SetReviewFont() {
  LOGFONTW font{};
  wcscpy_s(font.lfFaceName, GetDefaultFontFaceName().c_str());
  font.lfHeight = -MulDiv(10, ::ui::WindowDpi(ui->view), 72);
  HFONT next = CreateFontIndirectW(&font);
  if (!next)
    return;
  for (HWND child = GetWindow(ui->view, GW_CHILD); child;
       child = GetWindow(child, GW_HWNDNEXT))
    SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(next), TRUE);
  ui_fonts::ReplaceSharedFont(ui_fonts::SharedFont::Interface, next);
}
std::wstring T(const wchar_t *id) {
  return localization::Text(std::wstring(L"recovery.app.") + id);
}
std::wstring Common(const wchar_t *id) {
  return localization::Text(std::wstring(L"recovery.demo.") + id);
}
void Status(const wchar_t *id) {
  if (ui->status)
    SetWindowTextW(ui->status, T(id).c_str());
}
HWND Control(HWND owner, const wchar_t *kind, const std::wstring &text,
             DWORD style, int id) {
  if (wcscmp(kind, L"STATIC") == 0)
    style |= SS_NOPREFIX;
  HWND window = CreateWindowExW(
      0, kind, text.c_str(), WS_CHILD | WS_VISIBLE | style, 0, 0, 10, 10, owner,
      reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), g_hInst, nullptr);
  if (window)
    SendMessageW(window, WM_SETFONT, reinterpret_cast<WPARAM>(g_hUIFont), TRUE);
  return window;
}
std::wstring Description(const Annotation &annotation, bool detail = false) {
  const wchar_t *key = L"annotation";
  switch (annotation.type) {
  case Annotation::Type::TextBox:
    key = L"text";
    break;
  case Annotation::Type::MathBox:
    key = L"math";
    break;
  case Annotation::Type::Shape:
    key = L"shape";
    break;
  case Annotation::Type::Freehand:
    key = L"freehand";
    break;
  case Annotation::Type::Line:
    key = L"line";
    break;
  case Annotation::Type::Arrow:
    key = L"arrow";
    break;
  case Annotation::Type::Wave:
    key = L"wave";
    break;
  case Annotation::Type::MarkerFree:
    key = L"free_marker";
    break;
  case Annotation::Type::MarkerText:
    key = L"text_marker";
    break;
  case Annotation::Type::TextColor:
    key = L"text_color";
    break;
  case Annotation::Type::LinkMarker:
    key = L"link_marker";
    break;
  }
  auto label =
      localization::Text(std::wstring(L"readonly.clrop.kind.") + key) + L" · " +
      Common(L"page_prefix") +
      std::to_wstring(static_cast<long long>(annotation.pageIndex) + 1);
  if (detail && !annotation.text.empty()) {
    label += L"\r\n\r\n" + annotation.text;
  } else if (!annotation.text.empty()) {
    auto snippet = annotation.text.substr(0, 100);
    if (!snippet.empty() && snippet.back() >= 0xd800 &&
        snippet.back() <= 0xdbff)
      snippet.pop_back();
    std::replace(snippet.begin(), snippet.end(), L'\r', L' ');
    std::replace(snippet.begin(), snippet.end(), L'\n', L' ');
    label += L" — " + snippet;
  }
  return label;
}
std::wstring LogicalLines(std::wstring_view text) {
  std::wstring result;
  for (size_t i = 0; i < text.size(); ++i) {
    if (text[i] == L'\r') {
      result += L'\n';
      if (i + 1 < text.size() && text[i + 1] == L'\n')
        ++i;
    } else
      result += text[i];
  }
  return result;
}
bool Protect() {
  if (ui->review.isNote && ui->noteReady && ui->editor && !ui->updating &&
      !ui->candidate.saved) {
    const int n = GetWindowTextLengthW(ui->editor);
    std::wstring text(static_cast<size_t>(n) + 1, L'\0');
    const int copied = GetWindowTextW(ui->editor, text.data(), n + 1);
    if (n > 0 && copied == 0) {
      Status(L"protect_failed");
      return false;
    }
    text.resize(static_cast<size_t>(copied));
    if (!text_encoding::IsWellFormedUtf16(text)) {
      Status(L"protect_failed");
      return false;
    }
    // RichEdit normalizes line endings. A view-only round trip must not
    // rewrite the original bytes merely because LF was displayed as CRLF.
    if (LogicalLines(text) != LogicalLines(UTF8ToWide(ui->candidate.note)))
      ui->candidate.note = WideToUTF8(text);
  }
  if (!file_output::ProtectStageRecovery(ui->review, ui->candidate)) {
    Status(L"protect_failed");
    return false;
  }
  ui->review.candidate = ui->candidate;
  return true;
}
void Layout() {
  RECT r{};
  GetClientRect(ui->view, &r);
  const int w = r.right, h = r.bottom;
  const int gap = Px(10), top = Px(kReviewBannerHeight + 10), bottom = h - gap;
  const int left = std::min(w / 4, Px(328));
  const int right = std::min(std::max(w / 4, Px(244)), Px(328));
  const int centerX = left + 2 * gap, rightX = w - right - gap;
  const int centerW = rightX - centerX - gap;
  const int heading = Px(25), row = Px(29), step = row + Px(5);
  const bool note = ui->review.isNote;
  auto move = [](HWND window, int x, int y, int width, int height) {
    MoveWindow(window, x, y, std::max(1, width), std::max(1, height), TRUE);
  };
  const int detailY = top + (bottom - top) * 3 / 5;
  move(ui->sourceTitle, gap, top, left, heading);
  move(ui->target, gap, top + heading, left, Px(264));
  const int treeTop = top + heading + step;
  move(ui->tree, gap, treeTop, left, detailY - treeTop - gap);
  move(ui->detailTitle, gap, detailY, left, heading);
  move(ui->detail, gap, detailY + heading, left, bottom - detailY - heading);
  move(ui->previewTitle, centerX, top, centerW, heading);
  move(note ? ui->editor : g_hPdfView, centerX, top + heading, centerW,
       bottom - top - heading);

  const int statusHeight = Px(68);
  const int actionY = bottom - (heading + 5 * step + statusHeight +
                                 (ui->review.incomplete ? Px(39) : 0));
  move(ui->finalTitle, rightX, top, right, heading);
  move(note ? ui->overview : ui->list, rightX, top + heading, right,
       actionY - top - heading - gap);
  move(ui->actionsTitle, rightX, actionY, right, heading);
  int y = actionY + heading;
  const auto button = [&](int id, int x, int width, int height) {
    move(GetDlgItem(ui->view, id), x, y, width, height);
  };
  move(ui->label, rightX, y, right, Px(170));
  y += step;
  const int half = (right - gap) / 2;
  button(ApplySource, rightX, note ? right : half, row);
  if (!note)
    button(AddText, rightX + half + gap, right - half - gap, row);
  y += step;
  button(Undo, rightX, half, row);
  button(Redo, rightX + half + gap, right - half - gap, row);
  y += step;
  if (ui->review.incomplete) {
    button(Partial, rightX, right, Px(37));
    y += Px(39);
  }
  button(SaveAs, rightX, right, row);
  y += step;
  button(Save, rightX, half, row);
  button(Defer, rightX + half + gap, right - half - gap, row);
  y += step;
  move(ui->status, rightX, y, right, statusHeight);
  // The PDF selector belongs to the document heading, like the main view.
  if (!note) {
    const int pickWidth = std::min(Px(142), centerW * 2 / 3);
    move(GetDlgItem(ui->view, ChoosePdf), centerX + centerW - pickWidth, top - Px(3),
         pickWidth, heading);
    move(ui->previewTitle, centerX, top, centerW - pickWidth - gap, heading);
  }
  InvalidateRect(ui->view, nullptr, TRUE);
}
const wchar_t *LabelText(ReviewLabel label) {
  switch (label) {
  case ReviewLabel::Resolved:
    return L"label_resolved";
  case ReviewLabel::NeedsReview:
    return L"label_needs_review";
  default:
    return L"label_unreviewed";
  }
}
ReviewLabel LabelOf(ReviewItem item) {
  const auto it = ui->candidate.labels.find(item);
  return it == ui->candidate.labels.end() ? ReviewLabel::Unreviewed : it->second;
}
const TreeEntry *EntryAt(LPARAM index) {
  if (index <= 0 || static_cast<size_t>(index) > ui->items.size())
    return nullptr;
  return &ui->items[static_cast<size_t>(index) - 1];
}
const TreeEntry *SelectedEntry() {
  TVITEMW item{};
  item.mask = TVIF_PARAM;
  item.hItem = TreeView_GetSelection(ui->tree);
  return item.hItem && TreeView_GetItem(ui->tree, &item) ? EntryAt(item.lParam)
                                                        : nullptr;
}
std::wstring ItemTitle(ReviewItem item) {
  const auto &source = ui->review.sources[item.source];
  auto title = item.annotation ? Description(source.annotations[item.annotation - 1])
                               : source.title;
  const auto label = LabelOf(item);
  if (label != ReviewLabel::Unreviewed)
    title = L"[" + T(LabelText(label)) + L"] " + title;
  return title;
}
std::wstring SourceDate(uint64_t value) {
  FILETIME utc{static_cast<DWORD>(value), static_cast<DWORD>(value >> 32)};
  SYSTEMTIME time{}, local{};
  wchar_t date[128]{}, clock[128]{};
  if (!value || !FileTimeToSystemTime(&utc, &time) ||
      !SystemTimeToTzSpecificLocalTime(nullptr, &time, &local) ||
      !GetDateFormatW(LOCALE_USER_DEFAULT, DATE_SHORTDATE, &local, nullptr, date, 128) ||
      !GetTimeFormatW(LOCALE_USER_DEFAULT, 0, &local, nullptr, clock, 128))
    return T(L"date_unknown");
  return std::wstring(date) + L" " + clock;
}
void FillTree() {
  auto insert = [](HTREEITEM parent, const std::wstring &title, LPARAM index = 0) {
    TVINSERTSTRUCTW value{};
    value.hParent = parent;
    value.hInsertAfter = TVI_LAST;
    value.item.mask = TVIF_TEXT | TVIF_PARAM;
    value.item.pszText = const_cast<wchar_t *>(title.c_str());
    value.item.lParam = index;
    return TreeView_InsertItem(ui->tree, &value);
  };
  auto insertItem = [&](HTREEITEM parent, ReviewItem item) {
    const auto handle = insert(parent, ItemTitle(item),
                               static_cast<LPARAM>(ui->items.size() + 1));
    if (handle)
      ui->items.push_back({item, handle});
    return handle;
  };
  auto filename = ui->review.originalTarget.filename().wstring();
  if (filename.empty())
    filename = T(L"target_unknown");
  std::map<std::wstring, HTREEITEM> files;
  HTREEITEM initial = nullptr;
  for (size_t i = 0; i < ui->review.sources.size(); ++i) {
    const auto &source = ui->review.sources[i];
    const auto date = i ? SourceDate(source.recordedAt) : T(L"saved_source");
    auto found = files.find(date);
    if (found == files.end()) {
      const auto branch = insert(TVI_ROOT, date);
      const auto file = branch ? insert(branch, filename) : nullptr;
      if (!file)
        continue;
      TreeView_Expand(ui->tree, branch, TVE_EXPAND);
      found = files.emplace(date, file).first;
    }
    const auto group = insertItem(found->second, {i});
    if (!group)
      continue;
    for (size_t j = 0; j < source.annotations.size(); ++j)
      insertItem(group, {i, j + 1});
    TreeView_Expand(ui->tree, found->second, TVE_EXPAND);
    if (!initial || i == 1)
      initial = group;
    if (i == 1 && !source.annotations.empty())
      TreeView_Expand(ui->tree, group, TVE_EXPAND);
  }
  if (initial)
    TreeView_SelectItem(ui->tree, initial);
}
bool Editable() {
  return ui->review.recoverable && !ui->candidate.saved &&
         (ui->review.isNote ? ui->noteReady : ui->pdfReady);
}
bool CanSave() {
  return Editable() && (!ui->review.incomplete || ui->candidate.partialAccepted);
}
bool CanApply(ReviewItem item) {
  if (!Editable() || !item.source || item.source >= ui->review.sources.size())
    return false;
  const auto &source = ui->review.sources[item.source];
  return ui->review.isNote ? !source.note.empty() : !source.annotations.empty();
}
void RefreshActions() {
  const auto *entry = SelectedEntry();
  const bool labelable = entry && entry->item.source && !ui->candidate.saved;
  SendMessageW(ui->label, CB_SETCURSEL,
               labelable ? static_cast<WPARAM>(LabelOf(entry->item)) : -1, 0);
  EnableWindow(ui->label, labelable);
  EnableWindow(GetDlgItem(ui->view, ApplySource), entry && CanApply(entry->item));
  EnableWindow(GetDlgItem(ui->view, AddText), Editable());
  EnableWindow(GetDlgItem(ui->view, ChoosePdf), !ui->candidate.saved);
  const bool note = ui->review.isNote;
  SendMessageW(ui->editor, EM_SETREADONLY, !Editable(), 0);
  EnableWindow(GetDlgItem(ui->view, Undo),
               Editable() && (note ? SendMessageW(ui->editor, EM_CANUNDO, 0, 0) != 0
                                   : !ui->undo.empty()));
  EnableWindow(GetDlgItem(ui->view, Redo),
               Editable() && (note ? SendMessageW(ui->editor, EM_CANREDO, 0, 0) != 0
                                   : !ui->redo.empty()));
  const bool maySave = CanSave();
  EnableWindow(GetDlgItem(ui->view, Save),
               ui->candidate.saved || (maySave && ui->candidate.targetConfirmed));
  EnableWindow(GetDlgItem(ui->view, SaveAs), maySave);
  EnableWindow(GetDlgItem(ui->view, Partial), !ui->candidate.saved);
  const auto nodes = ReviewNodes();
  if (note) {
    std::wstring summary;
    for (const auto &node : nodes) {
      if (!summary.empty())
        summary += L"\r\n\r\n";
      summary += node.title + L"\r\n" + node.detail;
    }
    SetWindowTextW(ui->overview, summary.c_str());
  }
  RECT banner{};
  GetClientRect(ui->view, &banner);
  banner.bottom = Px(kReviewBannerHeight);
  InvalidateRect(ui->view, &banner, FALSE);
}
void ShowSelection() {
  if (!ui->detail || !ui->label)
    return;
  const auto *entry = SelectedEntry();
  std::wstring detail;
  if (entry) {
    const auto &source = ui->review.sources[entry->item.source];
    if (ui->review.isNote)
      detail = UTF8ToWide(source.note);
    else if (entry->item.annotation)
      detail = Description(source.annotations[entry->item.annotation - 1], true);
    else
      detail = localization::Format(L"recovery.app.node.final_count",
                                     {{L"COUNT", std::to_wstring(source.annotations.size())}});
  }
  SetWindowTextW(ui->detail, detail.c_str());
  RefreshActions();
}
void SetLabel() {
  const auto *entry = SelectedEntry();
  const auto selected = SendMessageW(ui->label, CB_GETCURSEL, 0, 0);
  if (!entry || !entry->item.source || ui->candidate.saved || selected < 0 ||
      selected > static_cast<LRESULT>(ReviewLabel::NeedsReview))
    return;
  const auto label = static_cast<ReviewLabel>(selected);
  const auto previous = LabelOf(entry->item);
  if (label == previous)
    return;
  if (label == ReviewLabel::Unreviewed)
    ui->candidate.labels.erase(entry->item);
  else
    ui->candidate.labels[entry->item] = label;
  if (!Protect()) {
    if (previous == ReviewLabel::Unreviewed)
      ui->candidate.labels.erase(entry->item);
    else
      ui->candidate.labels[entry->item] = previous;
    RefreshActions();
    return;
  }
  auto title = ItemTitle(entry->item);
  TVITEMW item{};
  item.hItem = entry->handle;
  item.mask = TVIF_TEXT;
  item.pszText = title.data();
  TreeView_SetItem(ui->tree, &item);
  Status(L"label_saved");
}
void SelectFinal(int index) {
  if (!ui->pdfReady || index < 0 ||
      static_cast<size_t>(index) >= ui->candidate.annotations.size())
    return;
  const auto &annotation = ui->candidate.annotations[static_cast<size_t>(index)];
  JumpToPdfPoint(g_hPdfView, annotation.pageIndex,
                 (annotation.x1 + annotation.x2) / 2,
                 (annotation.y1 + annotation.y2) / 2);
}
void Refresh() {
  ui->updating = true;
  if (ui->review.isNote) {
    const auto text = UTF8ToWide(ui->candidate.note);
    const bool set = SetWindowTextW(ui->editor, text.c_str()) != FALSE;
    const int length = GetWindowTextLengthW(ui->editor);
    std::wstring shown(static_cast<size_t>(length) + 1, L'\0');
    GetWindowTextW(ui->editor, shown.data(), length + 1);
    shown.resize(static_cast<size_t>(length));
    ui->noteReady = set && LogicalLines(shown) == LogicalLines(text);
    if (!ui->noteReady)
      Status(L"unreadable");
  } else {
    g_annots = ui->candidate.annotations;
    g_annotsDirty = g_annotsNeedsIntegrate = false;
    SendMessageW(ui->list, LB_RESETCONTENT, 0, 0);
    for (const auto &annotation : ui->candidate.annotations) {
      const auto label = Description(annotation);
      SendMessageW(ui->list, LB_ADDSTRING, 0,
                   reinterpret_cast<LPARAM>(label.c_str()));
    }
    InvalidateRect(g_hPdfView, nullptr, FALSE);
  }
  const auto filename = (ui->review.isNote ? ui->review.originalTarget
                                           : ui->candidate.pdf).filename().wstring();
  const auto heading = Common(ui->review.isNote ? L"final_note" : L"final_preview") +
                       (filename.empty() ? L"" : L" — " + filename);
  SetWindowTextW(ui->previewTitle, heading.c_str());
  ui->updating = false;
  RefreshActions();
}
void CancelDrag() {
  ui->drag.reset();
  if (GetCapture() == ui->view)
    ReleaseCapture();
}
bool DropTarget(POINT screen) {
  const HWND target = WindowFromPoint(screen);
  return ui->review.isNote ? target == ui->editor
                          : target == g_hPdfView || IsChild(g_hPdfView, target) ||
                                target == ui->list;
}
void AddAnnotations(const std::vector<Annotation> &source) {
  for (const auto &annotation : source)
    if (annotation.pageIndex < 0 || annotation.pageIndex >= g_pdf.pageCount) {
      Status(L"annotation_page_missing");
      return;
    }
  auto next = ui->candidate;
  if (!AppendAnnotations(&next.annotations, source)) {
    Status(L"operation_failed");
    return;
  }
  ui->undo.push_back(ui->candidate.annotations);
  if (!file_output::ProtectStageRecovery(ui->review, next)) {
    ui->undo.pop_back();
    Status(L"protect_failed");
    return;
  }
  const int first = static_cast<int>(ui->candidate.annotations.size());
  ui->redo.clear();
  ui->candidate = std::move(next);
  ui->review.candidate = ui->candidate;
  Refresh();
  SendMessageW(ui->list, LB_SETCURSEL, first, 0);
  SelectFinal(first);
  Status(L"added");
}
void InsertNote(const Source &source, const POINT *screen) {
  if (::ui::IsImeComposingOnWindow(ui->editor))
    return;
  CHARRANGE selection{};
  SendMessageW(ui->editor, EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&selection));
  LONG caret = selection.cpMax;
  if (screen) {
    POINT client = *screen;
    ScreenToClient(ui->editor, &client);
    const POINTL position{client.x, client.y};
    caret = static_cast<LONG>(SendMessageW(ui->editor, EM_CHARFROMPOS, 0,
                                           reinterpret_cast<LPARAM>(&position)));
  }
  auto text = UTF8ToWide(source.note);
  const auto limit = static_cast<size_t>(SendMessageW(ui->editor, EM_GETLIMITTEXT, 0, 0));
  const auto length = static_cast<size_t>(GetWindowTextLengthW(ui->editor));
  if (caret < 0 || text.find(L'\0') != std::wstring::npos || length > limit ||
      text.size() > limit - length) {
    Status(L"operation_failed");
    return;
  }
  CHARRANGE at{caret, caret};
  SendMessageW(ui->editor, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&at));
  SendMessageW(ui->editor, EM_STOPGROUPTYPING, 0, 0);
  ui->updating = true;
  SendMessageW(ui->editor, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(text.c_str()));
  ui->updating = false;
  SetFocus(ui->editor);
  if (Protect())
    Status(L"note_inserted");
  RefreshActions();
}
void Apply(ReviewItem item, const POINT *screen = nullptr) {
  if (!CanApply(item))
    return;
  const auto &source = ui->review.sources[item.source];
  if (ui->review.isNote)
    InsertNote(source, screen);
  else if (item.annotation)
    AddAnnotations({source.annotations[item.annotation - 1]});
  else
    AddAnnotations(source.annotations);
}
void History(bool undo) {
  if (!Editable())
    return;
  if (ui->review.isNote) {
    SendMessageW(ui->editor, undo ? EM_UNDO : EM_REDO, 0, 0);
    RefreshActions();
    return;
  }
  auto &from = undo ? ui->undo : ui->redo;
  auto &to = undo ? ui->redo : ui->undo;
  if (from.empty())
    return;
  auto next = ui->candidate;
  next.annotations = from.back();
  to.push_back(ui->candidate.annotations);
  if (!file_output::ProtectStageRecovery(ui->review, next)) {
    to.pop_back();
    Status(L"protect_failed");
    return;
  }
  ui->candidate = std::move(next);
  from.pop_back();
  ui->review.candidate = ui->candidate;
  Refresh();
}
void PlaceText(POINT point) {
  if (!ui->placingText || !Editable())
    return;
  Annotation annotation;
  if (!BuildRecoveryPdfTextBox(point, &annotation)) {
    Status(L"text_position");
    return;
  }
  ui->placingText = false;
  const auto title = T(L"add_text");
  const bool entered = [&] {
    const HWND owner = ui->view;
    EnableWindow(owner, FALSE);
    struct RestoreOwner {
      HWND window;
      ~RestoreOwner() {
        if (IsWindow(window)) {
          EnableWindow(window, TRUE);
          SetFocus(g_hPdfView);
        }
      }
    } restore{owner};
    return PromptSimpleText(owner, title, L"", annotation.text);
  }();
  if (!entered ||
      annotation.text.find_first_not_of(L" \t\r\n") == std::wstring::npos) {
    Status(L"text_canceled");
    return;
  }
  if (!text_encoding::IsWellFormedUtf16(annotation.text)) {
    Status(L"operation_failed");
    return;
  }
  FinalizeTextBoxAnnotationLayout(annotation);
  AddAnnotations({std::move(annotation)});
}
void Finish(ReviewExit result, size_t target = 0) {
  if (!Protect())
    return;
  if (result == ReviewExit::SwitchTarget)
    ui->targetIndex = target;
  ui->result = result;
  ui->done = true;
  DestroyWindow(ui->view);
}
bool SaveCandidate(const std::filesystem::path &destination = {}) {
  if (!ui->candidate.saved && !CanSave()) {
    Status(!Editable() ? (ui->review.isNote ? L"unreadable" : L"choose_pdf_required")
                       : L"accept_partial");
    return false;
  }
  if (!Protect())
    return false;
  if (!file_output::SaveStageRecovery(ui->review, ui->candidate, destination)) {
    RefreshActions();
    Status(L"save_failed");
    return false;
  }
  Finish(ReviewExit::Saved);
  return true;
}
void SaveAsNew();
void RequestClose() {
  if (ui->closing)
    return;
  ui->closing = true;
  SilentDialogOptions options;
  options.title = T(L"title");
  options.message = T(L"close_question");
  options.buttons = SilentDialogButtons::YesNoCancel;
  options.yesLabel = T(L"save_close");
  options.noLabel = T(L"defer_close");
  options.cancelLabel = T(L"continue");
  options.defaultResult = SilentDialogResult::Cancel;
  options.escapeResult = SilentDialogResult::Cancel;
  const auto result = ShowSilentDialog(ui->view, options);
  ui->closing = false;
  if (result == SilentDialogResult::Yes) {
    if (ui->candidate.saved || ui->candidate.targetConfirmed)
      (void)SaveCandidate();
    else if (CanSave())
      SaveAsNew();
    else
      (void)SaveCandidate();
  } else if (result == SilentDialogResult::No)
    Finish(ReviewExit::Deferred);
}
void ChooseTarget() {
  ui->placingText = false;
  wchar_t file[32768]{};
  const auto title = T(L"choose_pdf");
  OPENFILENAMEW dialog{};
  dialog.lStructSize = sizeof(dialog);
  dialog.hwndOwner = ui->view;
  dialog.lpstrFile = file;
  dialog.nMaxFile = 32768;
  dialog.lpstrFilter = L"PDF (*.pdf)\0*.pdf\0\0";
  dialog.lpstrTitle = title.c_str();
  dialog.Flags =
      OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR | OFN_DONTADDTORECENT;
  if (!GetOpenFileNameW(&dialog))
    return;
  if (!ui->review.originalTarget.empty())
    ui->originalPdfExists =
        GetFileAttributesW(ToExtendedWin32PathIfAbsoluteLocal(ui->review.originalTarget).c_str()) !=
        INVALID_FILE_ATTRIBUTES;
  std::unique_ptr<DocumentOpenLockCandidate> lock;
  if (ui->review.originalTarget.empty() ||
      document_source_protection::Key(ui->review.originalTarget) !=
          document_source_protection::Key(file)) {
    std::wstring error;
    lock = std::make_unique<DocumentOpenLockCandidate>(file, &error);
    if (!lock->acquired()) {
      Status(L"operation_failed");
      return;
    }
  }
  auto next = ui->candidate;
  if (!file_output::SelectStageRecoveryPdf(ui->review, next, file)) {
    Status(L"operation_failed");
    return;
  }
  ui->pdfReady = LoadPdfDocument(g_hPdfView, next.pdf.wstring());
  if (!ui->pdfReady) {
    ui->candidate.targetConfirmed = false;
    (void)Protect();
    Refresh();
    Status(L"choose_pdf_required");
    return;
  }
  ui->selectedPdfLock = std::move(lock);
  ui->candidate = std::move(next);
  ui->review.candidate = ui->candidate;
  ui->undo.clear();
  ui->redo.clear();
  Refresh();
  Status(L"pdf_selected");
}
void SaveAsNew() {
  wchar_t file[32768]{};
  wcscpy_s(file, ui->review.isNote ? L"recovered-note.md"
                                   : L"recovered-document.pdf");
  const auto title = T(L"save_as_close");
  OPENFILENAMEW dialog{};
  dialog.lStructSize = sizeof(dialog);
  dialog.hwndOwner = ui->view;
  dialog.lpstrFile = file;
  dialog.nMaxFile = 32768;
  dialog.lpstrTitle = title.c_str();
  dialog.lpstrFilter = ui->review.isNote ? L"Markdown (*.md)\0*.md\0\0"
                                         : L"PDF (*.pdf)\0*.pdf\0\0";
  dialog.lpstrDefExt = ui->review.isNote ? L"md" : L"pdf";
  dialog.Flags =
      OFN_EXPLORER | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_DONTADDTORECENT;
  if (GetSaveFileNameW(&dialog))
    (void)SaveCandidate(file);
}
LRESULT CALLBACK PdfGate(HWND window, UINT message, WPARAM wp, LPARAM lp,
                         UINT_PTR, DWORD_PTR) {
  switch (message) {
  case WM_LBUTTONDOWN:
    // The editor's native click path can follow link annotations before it
    // checks Pan mode. Own this gesture so preview input cannot open/edit a
    // different document. Native mouse-move handles navigation only.
    SetFocus(window);
    if (ui->placingText) {
      PlaceText({GET_X_LPARAM(lp), GET_Y_LPARAM(lp)});
      return 0;
    }
    if (g_pdf.pageCount > 0) {
      SetCapture(window);
      g_pdf.panning = true;
      g_pdf.panAnchor = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
      g_pdf.panStartX = g_pdf.scrollX;
      g_pdf.panStartY = g_pdf.scrollY;
      g_pdf.panAxisLock = decltype(g_pdf.panAxisLock)::None;
    }
    return 0;
  case WM_LBUTTONUP:
    g_pdf.panning = false;
    g_pdf.panAxisLock = decltype(g_pdf.panAxisLock)::None;
    if (GetCapture() == window)
      ReleaseCapture();
    return 0;
  case WM_MOUSEMOVE:
    if (!g_pdf.panning)
      return 0;
    break;
  case WM_SETCURSOR:
    if (ui->placingText && LOWORD(lp) == HTCLIENT) {
      SetCursor(LoadCursorW(nullptr, IDC_CROSS));
      return TRUE;
    }
    break;
  case WM_TOUCH:
    CloseTouchInputHandle(reinterpret_cast<HTOUCHINPUT>(lp));
    return 0;
  case WM_POINTERDOWN:
  case WM_POINTERUPDATE:
  case WM_POINTERUP:
  case WM_GESTURE:
  case WM_MBUTTONDOWN:
  case WM_MBUTTONUP:
  case WM_XBUTTONDOWN:
  case WM_XBUTTONUP:
  case WM_APPCOMMAND:
  case WM_HOTKEY:
    return 0;
  case WM_CHAR:
  case WM_IME_CHAR:
  case WM_IME_COMPOSITION:
  case WM_CONTEXTMENU:
  case WM_RBUTTONDOWN:
  case WM_RBUTTONUP:
  case WM_LBUTTONDBLCLK:
  case WM_DROPFILES:
  case WM_COMMAND:
  case WM_PASTE:
  case WM_CUT:
  case WM_CLEAR:
    return 0;
  case WM_KEYDOWN:
    if ((GetKeyState(VK_CONTROL) | GetKeyState(VK_MENU) |
         GetKeyState(VK_SHIFT)) &
        0x8000)
      return 0;
    if (wp != VK_LEFT && wp != VK_RIGHT && wp != VK_UP && wp != VK_DOWN &&
        wp != VK_PRIOR && wp != VK_NEXT && wp != VK_HOME && wp != VK_END)
      return 0;
    break;
  default:
    break;
  }
  return DefSubclassProc(window, message, wp, lp);
}
LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wp, LPARAM lp) {
  if (!ui)
    return DefWindowProcW(window, message, wp, lp);
  try {
    switch (message) {
    case WM_SYSCOMMAND:
      if ((wp & 0xfff0) == SC_MINIMIZE)
        return 0;
      break;
    case WM_SIZE:
      if (ui->status && wp != SIZE_MINIMIZED)
        Layout();
      return 0;
    case WM_GETMINMAXINFO: {
      auto *info = reinterpret_cast<MINMAXINFO *>(lp);
      MONITORINFO monitor{sizeof(monitor)};
      if (GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST),
                          &monitor)) {
        const auto &work = monitor.rcWork;
        const int dpi = ::ui::WindowDpi(window);
        info->ptMinTrackSize.x =
            std::min(work.right - work.left, static_cast<LONG>(MulDiv(880, dpi, 96)));
        info->ptMinTrackSize.y =
            std::min(work.bottom - work.top, static_cast<LONG>(MulDiv(620, dpi, 96)));
      }
      return 0;
    }
    case WM_DPICHANGED: {
      const auto &rect = *reinterpret_cast<const RECT *>(lp);
      SetReviewFont();
      SetWindowPos(window, nullptr, rect.left, rect.top, rect.right - rect.left,
                   rect.bottom - rect.top, SWP_NOZORDER | SWP_NOACTIVATE);
      if (ui->status)
        Layout();
      return 0;
    }
    case WM_CLOSE:
      RequestClose();
      return 0;
    case WM_PAINT:
      PaintReviewBand(window);
      return 0;
    case WM_ERASEBKGND:
      return 1;
    case WM_CTLCOLORSTATIC:
      // Headings and labels on white, not the gray dialog face.
      SetBkColor(reinterpret_cast<HDC>(wp), GetSysColor(COLOR_WINDOW));
      return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_WINDOW));
    case WM_QUERYENDSESSION:
      return Protect() ? TRUE : FALSE;
    case WM_ENDSESSION:
      if (wp) {
        if (Protect()) {
          ui->result = ReviewExit::Deferred;
          ui->done = true;
        }
      }
      return 0;
    case WM_NOTIFY: {
      const auto *header = reinterpret_cast<const NMHDR *>(lp);
      if (header->hwndFrom != ui->tree || ui->updating)
        return 0;
      if (header->code == TVN_SELCHANGEDW)
        ShowSelection();
      else if (header->code == TVN_BEGINDRAGW) {
        const auto *notification = reinterpret_cast<const NMTREEVIEWW *>(lp);
        const auto *entry = EntryAt(notification->itemNew.lParam);
        if (entry && CanApply(entry->item)) {
          ui->placingText = false;
          ui->drag = entry->item;
          SetCapture(ui->view);
        }
      }
      return 0;
    }
    case WM_MOUSEMOVE:
      if (ui->drag) {
        POINT point{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ClientToScreen(window, &point);
        SetCursor(LoadCursorW(nullptr, DropTarget(point) ? IDC_CROSS : IDC_NO));
      }
      return 0;
    case WM_LBUTTONUP:
      if (ui->drag) {
        const auto item = *ui->drag;
        POINT point{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ClientToScreen(window, &point);
        const bool accepted = DropTarget(point);
        CancelDrag();
        if (accepted)
          Apply(item, &point);
      }
      return 0;
    case WM_CAPTURECHANGED:
      if (ui->drag)
        CancelDrag();
      return 0;
    case WM_COMMAND:
      if (LOWORD(wp) == FinalList && HIWORD(wp) == LBN_SELCHANGE)
        SelectFinal(
            static_cast<int>(SendMessageW(ui->list, LB_GETCURSEL, 0, 0)));
      else if (LOWORD(wp) == LabelPicker && HIWORD(wp) == CBN_SELCHANGE)
        SetLabel();
      else if (LOWORD(wp) == TargetPicker && HIWORD(wp) == CBN_SELENDOK) {
        const auto index = SendMessageW(ui->target, CB_GETCURSEL, 0, 0);
        if (index >= 0 && static_cast<size_t>(index) != ui->targetIndex) {
          SendMessageW(ui->target, CB_SETCURSEL, ui->targetIndex, 0);
          Finish(ReviewExit::SwitchTarget, static_cast<size_t>(index));
        }
      }
      else if (LOWORD(wp) == NoteEditor && HIWORD(wp) == EN_CHANGE &&
                 !ui->updating && ui->review.isNote && !ui->candidate.saved) {
        (void)Protect();
        RefreshActions();
      } else if (HIWORD(wp) != BN_CLICKED)
        return 0;
      else if (LOWORD(wp) == Save)
        (void)SaveCandidate();
      else if (LOWORD(wp) == SaveAs)
        SaveAsNew();
      else if (LOWORD(wp) == Defer)
        Finish(ReviewExit::Deferred);
      else if (LOWORD(wp) == ChoosePdf)
        ChooseTarget();
      else if (LOWORD(wp) == Undo || LOWORD(wp) == Redo)
        History(LOWORD(wp) == Undo);
      else if (LOWORD(wp) == ApplySource) {
        if (const auto *entry = SelectedEntry())
          Apply(entry->item);
      } else if (LOWORD(wp) == AddText && Editable()) {
        ui->placingText = true;
        SetFocus(g_hPdfView);
        Status(L"text_position");
      } else if (LOWORD(wp) == Partial) {
        const bool previous = ui->candidate.partialAccepted;
        ui->candidate.partialAccepted =
            SendMessageW(GetDlgItem(window, Partial), BM_GETCHECK, 0, 0) ==
            BST_CHECKED;
        if (!Protect()) {
          ui->candidate.partialAccepted = previous;
          SendMessageW(GetDlgItem(window, Partial), BM_SETCHECK,
                       previous ? BST_CHECKED : BST_UNCHECKED, 0);
        }
        RefreshActions();
      }
      return 0;
    default:
      break;
    }
  } catch (...) {
    Status(L"operation_failed");
    return 0;
  }
  return DefWindowProcW(window, message, wp, lp);
}

// Keep the saving prerequisites visible in the same window as the candidate.
std::vector<recovery_visual::Node> ReviewNodes() {
  using recovery_visual::Mark;
  std::vector<recovery_visual::Node> nodes;
  const auto F = [](const wchar_t *id,
                    const std::vector<std::pair<std::wstring_view, std::wstring>> &values) {
    return localization::Format(std::wstring(L"recovery.app.node.") + id, values);
  };
  const size_t failed = ui->review.sources.empty() ? 0 : ui->review.sources.size() - 1;
  nodes.push_back({T(L"node.stage"),
                   F(ui->review.incomplete ? L"stage_partial" : L"stage_detail",
                     {{L"COUNT", std::to_wstring(failed)}}),
                   ui->review.incomplete ? Mark::Warn : Mark::Ok});
  if (ui->review.isNote) {
    const bool exists = ui->candidate.destinationExists;
    nodes.push_back({T(L"node.note"),
                     exists ? ui->review.originalTarget.filename().wstring()
                            : T(L"node.note_missing"),
                     exists ? Mark::Ok : Mark::Bad});
    const auto chars = UTF8ToWide(ui->candidate.note).size();
    const bool matchesOriginal =
        ui->review.sources.size() > 1 && ui->candidate.note == ui->review.sources[0].note;
    nodes.push_back({T(L"node.final_text"),
                     chars == 0 ? T(L"node.final_empty")
                     : matchesOriginal
                         ? F(L"final_differs", {{L"COUNT", std::to_wstring(chars)}})
                         : F(L"final_chars", {{L"COUNT", std::to_wstring(chars)}}),
                     chars == 0 || matchesOriginal ? Mark::Warn : Mark::Ok});
    nodes.push_back({T(L"node.dest"),
                     T(ui->candidate.targetConfirmed ? L"node.dest_original_note"
                                                     : L"node.dest_save_as"),
                     ui->candidate.targetConfirmed ? Mark::Ok : Mark::Warn});
  } else {
    const bool chosen = ui->pdfReady;
    nodes.push_back({T(L"node.pdf"),
                     chosen ? ui->candidate.pdf.filename().wstring() : T(L"node.pdf_unset"),
                     chosen ? Mark::Ok : Mark::Bad});
    const auto count = ui->candidate.annotations.size();
    nodes.push_back({T(L"node.final_annotations"),
                     F(L"final_count", {{L"COUNT", std::to_wstring(count)}}),
                     count == 0 ? Mark::Warn : Mark::Ok});
    nodes.push_back({T(L"node.dest"),
                     T(ui->candidate.targetConfirmed ? L"node.dest_original_clrop"
                       : chosen ? L"node.dest_save_as" : L"node.dest_needs_pdf"),
                     ui->candidate.targetConfirmed ? Mark::Ok
                       : chosen ? Mark::Warn : Mark::Bad});
  }
  return nodes;
}

std::wstring ReviewWatermark() { return T(L"band.watermark"); }

void PaintReviewBand(HWND window) {
  PAINTSTRUCT ps{};
  HDC dc = BeginPaint(window, &ps);
  RECT rc{};
  GetClientRect(window, &rc);
  const auto nodes = ReviewNodes();
  std::wstring missing, check;
  for (const auto &node : nodes) {
    std::wstring &list = node.mark == recovery_visual::Mark::Bad    ? missing
                         : node.mark == recovery_visual::Mark::Warn ? check
                                                                    : missing;
    if (node.mark != recovery_visual::Mark::Bad && node.mark != recovery_visual::Mark::Warn)
      continue;
    list += (list.empty() ? std::wstring() : std::wstring(L"\u3001")) + node.title;
  }
  // Missing items block saving; items to check do not, but deserve a look.
  const std::wstring summary =
      !missing.empty() ? localization::Format(L"recovery.app.band.missing", {{L"ITEMS", missing}})
      : !check.empty() ? localization::Format(L"recovery.app.band.check", {{L"ITEMS", check}})
                       : T(L"band.ready");
  RECT banner{0, 0, rc.right, Px(kReviewBannerHeight)};
  recovery_visual::PaintBanner(dc, banner, g_hUIFont, GetSysColor(COLOR_WINDOW), T(L"band.title"),
                               T(L"band.warning"), summary);
  RECT rest{0, banner.bottom, rc.right, rc.bottom};
  const COLORREF back = GetSysColor(COLOR_WINDOW);
  HBRUSH brush = CreateSolidBrush(back);
  FillRect(dc, &rest, brush);
  DeleteObject(brush);
  EndPaint(window, &ps);
}

// The preview sits on white like the rest of the review; pages keep their own
// page color, so they still stand out from the surface.
void PaintPreviewWatermark(HDC dc, const RECT &area) {
  const COLORREF back = GetSysColor(COLOR_WINDOW);
  HBRUSH brush = CreateSolidBrush(back);
  FillRect(dc, &area, brush);
  DeleteObject(brush);
  recovery_visual::PaintWatermark(dc, area, g_hUIFont, back, ReviewWatermark());
}

// Shown in the preview while no PDF is loaded: what this review holds now
// and how to finish it. The main app's shortcut guide does not apply here.
empty_view_guide::Content RecoveryPreviewGuide() {
  empty_view_guide::Content content;
  if (!ui)
    return content;
  const auto text = [](const wchar_t *id) { return T(id); };
  const bool originalExists = ui->originalPdfExists;
  content.title = text(L"preview.title");
  content.usage = text(originalExists ? L"preview.usage_unloaded"
                                      : L"preview.usage_missing");
  content.generalTitle = text(L"preview.state_title");
  content.general.push_back(
      localization::Format(L"recovery.app.preview.state_original",
                           {{L"STATE", text(originalExists ? L"preview.present"
                                                           : L"preview.missing")}}));
  if (!ui->review.originalTarget.empty())
    content.general.push_back(ui->review.originalTarget.filename().wstring());
  content.general.push_back(localization::Format(
      L"recovery.app.preview.state_final",
      {{L"COUNT", std::to_wstring(ui->candidate.annotations.size())}}));
  const size_t failed = ui->review.sources.empty() ? 0 : ui->review.sources.size() - 1;
  content.general.push_back(localization::Format(
      L"recovery.app.preview.state_failed", {{L"COUNT", std::to_wstring(failed)}}));
  content.annotationTitle = text(L"preview.steps_title");
  for (const wchar_t *id : {L"preview.step_choose", L"preview.step_drag",
                            L"preview.step_save", L"preview.step_defer"})
    content.annotation.push_back(text(id));
  content.scrollHint = text(L"preview.scroll");
  return content;
}
} // namespace

ReviewExit RunStageRecoveryWindow(
    Review &review, HWND parent,
    const std::vector<std::filesystem::path> &targets, size_t &targetIndex) {
  WindowState state{review, review.candidate, targetIndex};
  ui = &state;
  struct Reset {
    HWND previousMain;
    ~Reset() {
      ClearPdfState();
      g_hPdfView = nullptr;
      g_hMainWnd = previousMain;
      g_annots.clear();
      g_pdfEmptyGuideProvider = nullptr;
      g_pdfHostBackgroundPainter = nullptr;
      ui = nullptr;
    }
  } reset{g_hMainWnd};
  g_pdfEmptyGuideProvider = RecoveryPreviewGuide;
  g_pdfHostBackgroundPainter = PaintPreviewWatermark;
  INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_WIN95_CLASSES};
  InitCommonControlsEx(&controls);
  HMODULE rich =
      LoadLibraryExW(L"Msftedit.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
  if (!rich)
    return ReviewExit::Failed;
  struct Unload {
    HMODULE module;
    ~Unload() { FreeLibrary(module); }
  } unload{rich};
  struct ReviewControls {
    HWND &view;
    ~ReviewControls() {
      if (view && IsWindow(view))
        DestroyWindow(view);
      ui_fonts::ReplaceSharedFont(ui_fonts::SharedFont::Interface, nullptr);
    }
  } owned{state.view};
  g_hInst = GetModuleHandleW(nullptr);
  g_toolMode = ToolMode::Pan;
  g_showAnnots = true;
  ui_fonts::ReplaceSharedFont(ui_fonts::SharedFont::Interface, CreateUIFont());
  WNDCLASSW wc{};
  wc.hInstance = g_hInst;
  wc.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  wc.lpfnWndProc = WindowProc;
  wc.lpszClassName = viewClass;
  RegisterClassW(&wc);
  wc.lpszClassName = kPdfViewClass;
  wc.lpfnWndProc = PdfViewProc;
  RegisterClassW(&wc);
  RECT work{};
  MONITORINFO monitor{sizeof(monitor)};
  if (parent && GetMonitorInfoW(MonitorFromWindow(parent, MONITOR_DEFAULTTONEAREST),
                                &monitor))
    work = monitor.rcWork;
  else if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0))
    work = {0, 0, 1280, 800};
  const int dpi = ::ui::WindowDpi(parent);
  const int width = std::min(static_cast<int>(work.right - work.left),
                             MulDiv(1280, dpi, 96));
  const int height = std::min(static_cast<int>(work.bottom - work.top),
                              MulDiv(810, dpi, 96));
  state.view = CreateWindowExW(
      WS_EX_CONTROLPARENT, viewClass, T(L"title").c_str(),
      (WS_OVERLAPPEDWINDOW & ~WS_MINIMIZEBOX) | WS_CLIPCHILDREN,
      work.left + (work.right - work.left - width) / 2,
      work.top + (work.bottom - work.top - height) / 2,
      width, height, parent, nullptr, g_hInst, nullptr);
  if (!state.view)
    return ReviewExit::Failed;
  g_hMainWnd = state.view;
  (void)::ui::ApplyAuxiliaryWindowCorners(state.view);
  SetReviewFont();
  const auto create = [&](const wchar_t *kind, const std::wstring &text,
                          DWORD style, int id = 0) {
    return Control(state.view, kind, text, style, id);
  };
  const DWORD textPane = WS_TABSTOP | WS_BORDER | ES_MULTILINE | ES_AUTOVSCROLL |
                         ES_NOHIDESEL | WS_VSCROLL;
  const bool note = review.isNote;
  if (!note && !review.originalTarget.empty())
    state.originalPdfExists =
        GetFileAttributesW(ToExtendedWin32PathIfAbsoluteLocal(review.originalTarget).c_str()) !=
        INVALID_FILE_ATTRIBUTES;
  state.sourceTitle = create(L"STATIC", T(L"sources"), 0);
  state.target = create(L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST |
                        WS_VSCROLL, TargetPicker);
  state.tree = create(WC_TREEVIEWW, L"", WS_TABSTOP | WS_BORDER | TVS_HASLINES |
                      TVS_LINESATROOT | TVS_HASBUTTONS | TVS_SHOWSELALWAYS, Sources);
  state.detailTitle = create(L"STATIC", T(L"source_detail"), 0);
  state.detail = create(MSFTEDIT_CLASS, L"", textPane | ES_READONLY, SourceDetail);
  state.previewTitle = create(L"STATIC", L"", SS_ENDELLIPSIS);
  if (!note)
    g_hPdfView = create(kPdfViewClass, L"", WS_TABSTOP | WS_VSCROLL | WS_HSCROLL);
  state.editor = create(MSFTEDIT_CLASS, L"", textPane | ES_WANTRETURN, NoteEditor);
  if (!note)
    ShowWindow(state.editor, SW_HIDE);
  HWND choose = note ? nullptr : create(L"BUTTON", T(L"choose_pdf"),
                                        WS_TABSTOP | BS_PUSHBUTTON, ChoosePdf);
  state.finalTitle = create(L"STATIC", note ? T(L"note_summary")
                                            : Common(L"final_annotations"), 0);
  if (note)
    state.overview = create(MSFTEDIT_CLASS, L"", textPane | ES_READONLY);
  else
    state.list = create(L"LISTBOX", L"",
                        WS_TABSTOP | WS_BORDER | WS_VSCROLL | LBS_NOTIFY, FinalList);
  state.actionsTitle = create(L"STATIC", T(L"actions"), 0);
  state.label = create(L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST |
                       WS_VSCROLL, LabelPicker);
  const std::pair<int, const wchar_t *> buttons[] = {
      {ApplySource, note ? L"insert_source" : L"apply_source"},
      {AddText, L"add_text"}, {Undo, L"undo"}, {Redo, L"redo"},
      {SaveAs, L"save_as_close"}, {Save, L"save_close"}, {Defer, L"defer_close"}};
  for (const auto &[id, key] : buttons) {
    if (note && id == AddText)
      continue;
    if (!create(L"BUTTON", T(key), WS_TABSTOP | BS_PUSHBUTTON, id))
      return ReviewExit::Failed;
  }
  if (review.incomplete) {
    HWND partial = create(L"BUTTON", T(L"partial"),
                          WS_TABSTOP | BS_AUTOCHECKBOX | BS_MULTILINE, Partial);
    if (!partial)
      return ReviewExit::Failed;
    SendMessageW(partial, BM_SETCHECK,
                 state.candidate.partialAccepted ? BST_CHECKED : BST_UNCHECKED, 0);
  }
  state.status = create(L"STATIC", T(!review.recoverable ? L"unreadable"
                                       : note ? L"note_hint" : L"pdf_hint"), 0);
  if (!state.sourceTitle || !state.target || !state.tree || !state.detailTitle || !state.detail ||
      !state.previewTitle || !state.editor || !state.finalTitle || !state.label ||
      !state.actionsTitle || !state.status ||
      (note ? !state.overview : (!state.list || !choose || !g_hPdfView ||
                                !SetWindowSubclass(g_hPdfView, PdfGate, 1, 0))))
    return ReviewExit::Failed;
  for (HWND richEdit : {state.editor, state.detail, state.overview}) {
    if (richEdit && SendMessageW(richEdit, EM_SETTEXTMODE,
                                TM_PLAINTEXT | TM_MULTILEVELUNDO, 0) != 0)
      return ReviewExit::Failed;
  }
  SendMessageW(state.editor, EM_SETEVENTMASK, 0, ENM_CHANGE);
  SendMessageW(state.editor, EM_EXLIMITTEXT, 0, 128 * 1024 * 1024);
  SendMessageW(state.detail, EM_EXLIMITTEXT, 0, 128 * 1024 * 1024);
  for (auto label : {ReviewLabel::Unreviewed, ReviewLabel::Resolved,
                     ReviewLabel::NeedsReview}) {
    const auto text = T(LabelText(label));
    SendMessageW(state.label, CB_ADDSTRING, 0,
                 reinterpret_cast<LPARAM>(text.c_str()));
  }
  for (const auto &target : targets) {
    const auto relative = target.lexically_relative(g_workspaceRoot);
    const auto name = target.empty() ? T(L"target_unknown")
                      : !relative.empty() && *relative.begin() != L".." ? relative.wstring()
                      : (target.parent_path().filename() / target.filename()).wstring();
    if (SendMessageW(state.target, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(name.c_str())) < 0)
      return ReviewExit::Failed;
  }
  SendMessageW(state.target, CB_SETDROPPEDWIDTH, Px(400), 0);
  SendMessageW(state.target, CB_SETCURSEL, targetIndex, 0);
  Layout();
  FillTree();
  ShowWindow(state.view, SW_SHOW);
  SetForegroundWindow(state.view);
  SetFocus(state.tree);
  if (!note && !state.candidate.pdf.empty()) {
    state.pdfReady = LoadPdfDocument(g_hPdfView, state.candidate.pdf.wstring());
    if (!state.pdfReady && !state.candidate.saved) {
      state.candidate.targetConfirmed = false;
      if (Protect())
        Status(L"choose_pdf_required");
    }
  }
  Refresh();
  MSG message{};
  while (!state.done) {
    const int result = GetMessageW(&message, nullptr, 0, 0);
    if (result <= 0) {
      if (result == 0)
        PostQuitMessage(static_cast<int>(message.wParam));
      break;
    }
    if (message.message == WM_KEYDOWN &&
        GetAncestor(message.hwnd, GA_ROOT) == state.view) {
      if (message.wParam == VK_ESCAPE && (state.drag || state.placingText)) {
        CancelDrag();
        if (state.placingText)
          Status(L"text_canceled");
        state.placingText = false;
        continue;
      }
      if (message.wParam == VK_F6) {
        CancelDrag();
        const HWND preview = note ? state.editor : g_hPdfView;
        const HWND focused = GetFocus();
        SetFocus(focused == state.target || focused == state.tree ||
                         focused == state.detail ? preview
                 : focused == preview ? GetDlgItem(state.view, Defer) : state.tree);
        continue;
      }
      if (message.wParam == VK_RETURN && message.hwnd == state.tree) {
        if (const auto *entry = SelectedEntry())
          Apply(entry->item);
        continue;
      }
      if (message.wParam == VK_RETURN && message.hwnd == g_hPdfView &&
          state.placingText) {
        RECT viewport{};
        GetClientRect(g_hPdfView, &viewport);
        PlaceText({viewport.right / 2, viewport.bottom / 2});
        continue;
      }
      if (message.wParam == VK_TAB &&
          (message.hwnd != state.editor || (GetKeyState(VK_CONTROL) & 0x8000))) {
        CancelDrag();
        const HWND next = GetNextDlgTabItem(
            state.view, GetFocus(), (GetKeyState(VK_SHIFT) & 0x8000) != 0);
        if (next)
          SetFocus(next);
        continue;
      }
    }
    if (::ui::ConsumeNoOpEdgeNavKeyForMultilineEdit(message))
      continue;
    // Preserve multiline editing on Enter, Esc and Tab. Native dialog routing
    // is used only for the other controls.
    if (message.hwnd != state.editor && IsDialogMessageW(state.view, &message))
      continue;
    TranslateMessage(&message);
    DispatchMessageW(&message);
  }
  return state.result;
}
} // namespace recovery

// file: features/automation/main_ui_automation.cpp
// UI automation scenarios of the main window, built only into the test
// executable (UiAutomationSourceFiles; PDF_NOTE_ENABLE_UI_AUTOMATION=1).
// The scenario bodies stay in main_ui_automation.cppinc and
// main_ui_open_work_tests.cppinc. They reach the main window's file-local
// helpers only through the test-only doors in main_automation_access.h.
#include "core/ui_automation_build.h"

#if PDF_NOTE_ENABLE_UI_AUTOMATION
#include "features/automation/main_automation_access.h"
#include "features/automation/ui_automation_support.h"

#include "bridge/pending_link_mode.h"
#include "core/app_core.h"
#include "ui/annot_tool_presentation.h"
#include "ui/shape_boundary_options.h"
#include "core/localization.h"
#include "core/fault_injection.h"
#include "core/preview_trace.h"
#include "core/workspace_relocation.h"
#include "core/workspace_layout.h"
#include "core/font_list.h"
#include "core/private_fonts.h"
#include "help/help.h"
#include "pdf_view/pdf_view.h"
#include "pdf_view/textbox_font_update.h"
#include "note_view/note_view.h"
#include "note/note_identity_store.h"
#include "note/note_link_markup.h"
#include "note/note_input_assist.h"
#include "file_output/file_output.h"
#include "recovery/stage_recovery.h"
#include "search/search.h"
#include "search/search_process.h"
#include "lecture_order/lecture_order.h"
#include "workspace/workspace_memo.h"
#include "settings/settings.h"
#include "resources/app_resource.h"
#include "ui/toolbar.h"
#include "ui/combobox_guard.h"
#include "ui/listbox_presentation.h"
#include "ui/listbox_scroll.h"
#include "ui/lists/local_path_actions.h"
#include "workspace/directory_hierarchy.h"
#include "workspace/directory_labels.h"
#include "workspace/session_last_open_store.h"
#include "workspace/session_file_organization.h"
#include "workspace/file_labels.h"
#include "workspace/list_label_batch.h"
#include "ui/application_shortcuts.h"
#include "ui/page_number.h"
#include "ui/office_conversion_progress.h"
#include "ui/noop_nav_guard.h"
#include "clrop/bridge.h"
#include "ui/splitter.h"
#include "core/atomic_write.h"
#include "diagnostics/normal_operations.h"
#include "diagnostics/managed_abnormal_exit_report.h"
#include "diagnostics/about_application.h"
#include "diagnostics/open_work_counters.h"
#include "workspace/workspace_config_io.h"
#include "ui/core/main_window_api.h"
#include "ui/core/setup_file_verification.h"
#include "workspace/temp_external_lectures.h"
#include "workspace/workspace_actions.h"
#include "ui/dialogs/dialogs.h"
#include "workspace/workspace_tree.h"
#include "workspace/directory_switch.h"
#include "workspace/file_ops.h"
#include "workspace/workspace_resource_identity.h"
#include "workspace/workspace_write_lock.h"
#include "app/main_close_policy.h"
#include "ui/menus/main_debug_menu.h"
#include "ui/dialogs/write_checks_dialog.h"
#include "ui/dialogs/pdf_pair_finder.h"
#include "ui/dialogs/pending_write_retry.h"
#include "diagnostics/write_checks.h"
#include "ui/menus/context_menu_helpers.h"
#include "core/identity_path_scope.h"
#include "app/main_escape_backup.h"
#include "app/readonly_viewer_launch.h"
#include "core/windows_command_line.h"
#include "ui/menus/main_menu_owner_draw.h"
#include "ui/theme_presentation.h"
#include "ui/menus/main_menu_snapshot.h"
#include "ui/menus/main_status_display.h"
#include "workspace/main_workspace_logs.h"
#include "ui/menus/menu_build.h"
#include "app/startup_document_route.h"
#include "app/startup_instance.h"
#include "app/startup_last_open_store.h"
#include "app/main_window_liveness_policy.h"
#include "app/main_window_recovery_notice.h"
#include "ui/core/wheel_routing.h"
#include "ui/dialogs/annot_math_panel.h"
#include "note_view/bottom_math_panel.h"
#include "ui/dialogs/export_dialog.h"
#include "ui/dialogs/export_commands.h"
#include "office/docx_space_protection.h"
#include "fpdf_edit.h"
#include "fpdf_save.h"
#include <richedit.h>
#include <commctrl.h>
#include <shlobj.h>
#include <imm.h>
#include <oleacc.h>
#include <wincodec.h>
#include <climits>
#include <chrono>
#include <iterator>
#include <regex>
#include <unordered_set>
#include <unordered_map>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cwchar>
#include <cwctype>
#include <fstream>
#include <limits>
#include <memory>
#include <set>
#include <sstream>
#include <vector>
#include "core/empty_note_file.h"

using namespace main_automation;

static bool RunUiAutomationMathRenderScenario(HWND owner, std::wstring* outError,
                                             bool renderedClickOnly = false,
                                             bool imeGeometryOnly = false);

#include "features/automation/main_ui_automation.cppinc"
#endif

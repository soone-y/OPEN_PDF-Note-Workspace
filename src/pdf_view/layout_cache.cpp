// file: pdf_view/layout_cache.cpp
// Page layout, scroll clamping, the background page render worker and the
// page bitmap/text caches of the PDF view, built as their own translation
// unit. The opt-in UI automation probes of the worker and the initial
// viewport live here too because they exercise this unit's private state.
#include "pdf_view/pdf_view_internal.h"

#include "core/workspace_layout.h"
#include "core/ui_automation_build.h"
#include "pdf_view/render_queue_policy.h"
#include "pdf_view/scroll_travel.h"
#include "pdf_view/text_edit_view_follow.h"
#include "pdf_view/view_rotation_record.h"
#include "pdf_view/text_input_accessibility.h"
#include "pdf_view/textbox_font_update.h"
#include "pdf_view/text_coverage.h"
#include "pdf_view/worker_render.h"
#include "pdf_view/path_multiply.h"
#include "pdf_view/marker_composite.h"
#include "pdf_view/magnifier_render.h"
#include "pdf_view/text_selection_pdfium.h"
#include "ui/scroll_input_win32.h"
#include "ui/empty_view_guide.h"
#include "ui/gdi_scoped.h"
#include "ui/shortcut_help.h"
#include "core/annotation_rotation.h"
#include "core/pdf_permissions.h"
#include "ui/quarter_turn_bitmap.h"
#include "ui/annotation_text_raster.h"
#include "ui/vertical_text_gdi.h"
#include "ui/core/main_window_api.h"
#include "bridge/view_bridge.h"
#include "core/ui_notify.h"
#include "core/localization.h"
#include "core/ui_prompts.h"
#include "math/math_render.h"
#include "math/math_source.h"
#include "file_output/file_output.h"
#include "clrop/bridge.h"
#include "clrop/json.h"
#include "clrop/hash.h"
#include "ui/dialogs/annot_math_panel.h"
#include "fpdf_save.h"
#include "fpdf_edit.h"
#include "fpdf_ppo.h"
#include "fpdf_javascript.h"
#include "core/atomic_write.h"
#include "diagnostics/normal_operations.h"
#include "diagnostics/open_work_counters.h"
#include "core/preview_trace.h"
#include "core/secure_memory.h"
#include "ui/dashed_shape_outline.h"
#include "workspace/workspace_write_lock.h"
#include "workspace/file_ops.h"
#include <algorithm>
#include <array>
#include <filesystem>
#include <chrono>
#include <sstream>
#include <iomanip>
#include <string_view>
#include <limits>
#include <condition_variable>
#include <cctype>
#include <cstdlib>
#include <cstdio>
#include <cwchar>
#include <cwctype>
#include <cstring>
#include <deque>
#include <fstream>
#include <cmath>
#include <mutex>
#include <thread>
#include <utility>
#include <map>
#include <unordered_map>
#include <optional>
#include <commctrl.h>
#include <imm.h>
#include <wincodec.h>

#include "pdf_view/layout_cache.cppinc"

#if PDF_NOTE_ENABLE_UI_AUTOMATION
#include "pdf_view/initial_viewport_work_tests.cppinc"
#include "pdf_view/worker_concurrency_tests.cppinc"
#endif

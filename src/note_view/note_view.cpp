// file: note_view/note_view.cpp
// NOTE: this module is intentionally split into implementation fragments.
// Keep the include order stable because later fragments depend on earlier shared helpers/state.

#include "bridge/note_link_targets.h"
#include "core/ui_prompts.h"
#include "core/note_text_metadata.h"
#include "core/identity_path_scope.h"
#include "note/note_cmdline.h"
#include "note/note_load_candidate.h"
#include "note/note_external_change.h"
#include "note_view/markup_text_metrics.h"
#include "note_view/note_edit_boundary.h"
#include "note_view/note_editor_window_cache.h"
#include "note/note_presentation_owner_input.h"
#include "note/note_file_policy.h"
#include "note/note_clro_markdown.h"
#include "note/note_auto_bullet.h"
#include "note/note_markdown_indent.h"
#include "note/note_markdown_shortcut.h"
#include "note/note_visible_text.h"
#include "note/note_bottom_space.h"
#include "diagnostics/normal_operations.h"
#include "diagnostics/open_work_counters.h"
#include "bridge/view_bridge.h"
#include "note/note_render_final_publication_passes.h"
#include "note/note_render_final_win32_adapter.h"
#include "ui/noop_nav_guard.h"
#include "ui/scroll_input_win32.h"
#include "ui/native_note_bottom_space.h"
#include "workspace/workspace_write_lock.h"
#include "workspace/file_ops.h"

enum class PaneNavContext {
    LeftPaneList,
    PdfPane,
    NotePane,
};

bool HandlePaneDirectionalNavigation(HWND owner, PaneNavContext context, HWND source, WPARAM vkey);

#include "note_view/note_find_session.h"
#include "note_view/note_visible_word_motion.h"
#include "note_view/note_segment_layout.h"
#include "note_view/note_render_line_builder.h"
#include "note_view_shared.cppinc"
#include "note_view_final_render.cppinc"
#include "note_view_note_ops.cppinc"
#include "note_view_bottom_panes.cppinc"
#include "note_view_input.cppinc"

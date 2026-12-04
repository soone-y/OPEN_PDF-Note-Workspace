# ノート実装の入口

| 変更すること | 最初に読む実装 |
| --- | --- |
| 本文、編集revision、Undo | [note_text_core](note_text_core.h)、[note_history](note_history.h)、[note_kernel](note_kernel.h) |
| ノートの識別、ビューへの束縛、一覧の索引 | [note_identity](note_identity.h)、[note_workspace_service](note_workspace_service.h)、[note_workspace_index](note_workspace_index.h)、[note_view_state](../note_view/note_view_state.h) |
| 読込と復元、外部書換え、保存 | [note_load_decode](note_load_decode.h)、[note_load_policy](note_load_policy.h)、[note_external_change](note_external_change.h)、[note_snapshot](../file_output/note_snapshot.h)、[note_persistence](note_persistence.h) |
| CLRO・Markdownの構文、解析結果の再利用 | [note_parser](note_parser.h)、[note_md4c_adapter](note_md4c_adapter.h)、[note_syntax_document](note_syntax_document.h)、[note_syntax_snapshot](note_syntax_snapshot.h) |
| 見た目、編集行の表示、座標・選択・IME | [note_presentation_owner_plan](note_presentation_owner_plan.h)、[note_render_layout_snapshot](note_render_layout_snapshot.h)、[note_render_final_publication](note_render_final_publication.h)、[note_view_final_render](../note_view/note_view_final_render.cppinc) |
| 数式の表示とキャッシュ | [note_math](note_math.h)、[note_math_render_cache](note_math_render_cache.h)、[math_render](../math/math_render.h) |
| 入力補助、コマンド行、出力 | [note_input_assist](note_input_assist.h)、[note_cmdline](note_cmdline.h)、[note_export](note_export.h) |

エディターのWin32接続は [note_view](../note_view/note_view.cpp) に集まる。読取専用表示と共有する構文処理を変更するときは [読取専用ビューアのビルド一覧](../../scripts/build/build_sources.json) も照合する。構文・本文と表示の局所検査は [ノート単体検査](../../tests/scripts/run_note_parser_tests.ps1) からたどれる。

// file: pdf_view/annotation_store.cpp
// Annotation loading, saving and history persistence for the PDF view, built
// as its own translation unit. The body stays in annotation_store.cppinc so
// the codec and parser unit tests can keep including it with
// PDF_NOTE_ANNOT_COMMAND_CODEC_ONLY / PDF_NOTE_ANNOT_HISTORY_PARSER_ONLY.
#include "pdf_view/pdf_view_internal.h"

#include "clrop/bridge.h"
#include "clrop/hash.h"
#include "clrop/json.h"
#include "core/annotation_rotation.h"
#include "core/localization.h"
#include "core/secure_memory.h"
#include "file_output/file_output.h"
#include "workspace/workspace_write_lock.h"

#include "pdf_view/annotation_store.cppinc"

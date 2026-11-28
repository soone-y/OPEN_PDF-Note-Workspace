# File Formats

| Extension | Purpose |
| --- | --- |
| `.clro` | The application's standard note format; UTF-8 text. New notes use it by default (change this with the **Default format for new notes** setting to `.md`, `.txt` or `.csv`). |
| `.md` / `.markdown` | Markdown-compatible notes without the `.clro`-only syntax; existing files are never renamed automatically. |
| `.tex` | Existing TeX source files. |
| `.txt` / `.csv` | Plain-text notes; `.csv` is not processed as a spreadsheet. |
| Additional allowed extensions | Extensions registered in the **Additional allowed note extensions** setting (for example `.log`, `.memo`) are handled as plain text like `.txt`. Register `.note` or similar extensions here to use them. PDF, Office, image and executable files and `.clrop` cannot be registered. |
| `.clrop` | Annotation data associated with a PDF, not a note. |

## Use an external folder

Register [Temporary Paths](Help_Reference.md#use-an-external-folder-through-temporary-paths) to work with external files without copying them. Saving, renaming and moving affect the actual registered files. Removing a registration leaves originals intact. Ordinary use does not require startup JSON editing. Field names and manual editing are in the [technical reference (Japanese)](https://soone-y.github.io/OPEN_PDF-Note-Workspace/introduction/core/data_schemas.html#3-%E8%B5%B7%E5%8B%95%E8%A8%AD%E5%AE%9A%E3%83%AF%E3%83%BC%E3%82%AF%E3%82%B9%E3%83%9A%E3%83%BC%E3%82%B9%E8%A8%AD%E5%AE%9A).

For searching external folders, use [search folders and groups](Help_Reference.md#search). Selecting a search folder grants no write access and does not register Temporary Paths. Saved groups are application-managed data in `__pdf_note_workspace__/__settings__/search_groups.bin` inside the workspace. Manage this file through Search rather than editing it as a note or annotation file.

## Format examples

`.clro` is UTF-8 text that people write. For example, a file named `research-notes.clro` can contain the following Markdown text:

```markdown
# Reading notes

- Check the figure on page 3.
- Review the annotations next time.
```

For `.clrop`, use the application's annotation tools rather than a text editor. [Data structures (Japanese)](https://soone-y.github.io/OPEN_PDF-Note-Workspace/introduction/core/data_schemas.html) contains JSON examples.

When annotating a PDF, the application creates a same-named `.clrop` file in the PDF's folder. Both the PDF and its `.clrop` file are required to view or edit annotations again. Move or share them together, and do not edit the `.clrop` manually or change its extension.

For the role and notation of `.clro`, see [`.clro` Note Format](CLRO_Note_Format.md). [Choose what to share](CLROP_Annotation_Format.md#choose-what-to-share) explains which files to send or export for editing in this application, reading in the companion viewer, or reading in another PDF application.

## Choose a format

- New structured notes: use `.clro`.
- Notes exchanged with Markdown tools: use `.md` or `.markdown`; application-specific formatting may differ elsewhere.
- Literal text: use `.txt`, or `.csv` to inspect/edit CSV as ordinary text without spreadsheet processing.
- Existing TeX source: open `.tex` as source.
- Office documents (`.docx` / `.pptx`): Full can convert them to PDF; dropping them only copies the original file. Lite has no conversion (see [Convert Office documents](Help_Reference.md#convert-office-documents)).
- PDF annotations: let the app manage `.clrop` beside the PDF.

Existing files keep their extension unless you explicitly rename them. Renaming does not convert their contents. `.clro` and Markdown notes share most formatting, but only `.clro` treats `__text__` as underline, disables underline-style (setext) headings, requires `|` at both ends of table rows, does not continue quotes and lists onto unmarked lines by default, and accepts fullwidth markup tags and a standalone line of three Japanese long-vowel marks (`U+30FC`) as a rule. Plain text does not interpret Markdown, math or note links. Images imported as PNG/JPG/JPEG remain images until you request one-page PDF conversion.

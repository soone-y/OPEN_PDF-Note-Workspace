#include "localization.h"

#include "locale_catalog.generated.h"

namespace localization {

std::wstring Text(std::wstring_view id) {
    return generated_locale_catalog::Text(id);
}

std::wstring Format(std::wstring_view id,
                    const std::vector<std::pair<std::wstring_view, std::wstring>>& values) {
    std::wstring text = Text(id);
    for (const auto& [name, value] : values) {
        const std::wstring token = L"{" + std::wstring(name) + L"}";
        size_t offset = 0;
        while ((offset = text.find(token, offset)) != std::wstring::npos) {
            text.replace(offset, token.size(), value);
            offset += value.size();
        }
    }
    return text;
}

const UiText& UserInterfaceText() {
    static const UiText text = generated_locale_catalog::BuildUiText();
    return text;
}

const UiText& ApplicationUiText(bool studentMode) {
    if (studentMode) return UserInterfaceText();

    static const UiText generic = [] {
        UiText text = UserInterfaceText();
        text.menuImportDirAsLecture = Text(L"ui.generic.menu_import_dir_as_lecture");
        text.menuImportDirAsSession = Text(L"ui.generic.menu_import_dir_as_session");
        text.menuNewLecture = Text(L"ui.generic.menu_new_lecture");
        text.btnNewLecture = Text(L"ui.generic.btn_new_lecture");
        text.btnNewSession = Text(L"ui.generic.btn_new_session");
        text.menuOpenLectureDir = Text(L"ui.generic.menu_open_lecture_dir");
        text.menuOpenSessionDir = Text(L"ui.generic.menu_open_session_dir");
        text.errNewClroNoSession = Text(L"ui.generic.err_new_clro_no_session");
        text.dlgNewLectureTitle = Text(L"ui.generic.dlg_new_lecture_title");
        text.dlgNewLectureLabel = Text(L"ui.generic.dlg_new_lecture_label");
        text.errLectureCreate = Text(L"ui.generic.err_lecture_create");
        text.dlgNewSessionTitle = Text(L"ui.generic.dlg_new_session_title");
        text.dlgNewSessionLabel = Text(L"ui.generic.dlg_new_session_label");
        text.errSessionCreate = Text(L"ui.generic.err_session_create");
        text.errSessionExists = Text(L"ui.generic.err_session_exists");
        text.errSessionNoLecture = Text(L"ui.generic.err_session_no_lecture");
        text.menuLectureOrder = Text(L"lecture_order.title");
        text.menuAddTempExternalLecture = Text(L"ui.generic.menu_add_temp_external_lecture");
        text.menuRemoveTempExternalLecture = Text(L"ui.generic.menu_remove_temp_external_lecture");
        text.menuResetLectureLastOpen = Text(L"ui.generic.menu_reset_lecture_last_open");
        text.menuResetSessionLastOpen = Text(L"ui.generic.menu_reset_session_last_open");
        text.menuRestoreLectureLastOpen = Text(L"ui.generic.menu_restore_lecture_last_open");
        text.menuRestoreSessionLastOpen = Text(L"ui.generic.menu_restore_session_last_open");
        text.menuDeleteLectureLastOpenBackup = Text(L"ui.generic.menu_delete_lecture_last_open_backup");
        text.menuDeleteSessionLastOpenBackup = Text(L"ui.generic.menu_delete_session_last_open_backup");
        if (IsEnglishBuild()) {
            text.menuOrganizeSessionFiles = Text(L"ui.generic.menu_organize_session_files");
        }
        return text;
    }();
    return generic;
}

bool IsEnglishBuild() {
#if PDF_NOTE_LOCALE_EN
    return true;
#else
    return false;
#endif
}

}  // namespace localization

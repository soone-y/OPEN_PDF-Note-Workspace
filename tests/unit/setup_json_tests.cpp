// Appended to the actual production helpers by test_setup_json_roundtrip.py.
// Every file operation is confined to the runner's disposable fixture.
static void Expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

static std::vector<std::wstring> FixtureDirs(const std::filesystem::path& exeDir) {
    return {
        (exeDir.parent_path() / L"external" / L"授業 資料" / L"notes").wstring(),
        (exeDir / L"relative" / L"授業 ] $& $1 $$ ' 資料").wstring(),
        (exeDir.parent_path() / L"external" / L"tab" / L"new" / L"back").wstring(),
        (exeDir.parent_path() / L"external" / (std::wstring(100, L'長') + L" 😀")).wstring(),
    };
}

static void CheckAnnotToolUiConfig() {
    const auto defaults = DefaultAnnotToolModeUiStates();
    const auto defaultJson = ReadAnnotToolUiConfig("{\n" + DefaultAnnotToolUiSetupJsonFields() + "}");
    Expect(defaultJson.order == DefaultAnnotToolModeUiOrder() && defaultJson.states == defaults,
           "default annotation settings did not round trip");

    const auto candidate = ReadAnnotToolUiConfig(R"({
        "readonlyViewer":{"annotToolModeOrder":["select"]},
        "annotToolModeOrder":["pan","unknown","pan","select"],
        "annotToolModeState":["pan:hide","pan=GREY","select:off","select:typo","unknown:on"]
    })");
    const std::vector<ToolMode> expectedOrder{ToolMode::Pan, ToolMode::Pan, ToolMode::Select};
    auto expectedStates = defaults;
    expectedStates[static_cast<size_t>(ToolMode::Pan)] = AnnotToolUiState::Disabled;
    expectedStates[static_cast<size_t>(ToolMode::Select)] = AnnotToolUiState::Disabled;
    Expect(candidate.order == expectedOrder && candidate.states == expectedStates,
           "annotation key parsing or precedence changed");

    auto completeOrder = DefaultAnnotToolModeUiOrder();
    const auto defaultPan = std::find(completeOrder.begin(), completeOrder.end(), ToolMode::Pan);
    Expect(defaultPan != completeOrder.end(), "default order is missing the pan tool");
    completeOrder.erase(defaultPan);
    completeOrder.insert(completeOrder.begin(), ToolMode::Pan);
    const auto prepared = PrepareAnnotToolUiConfig(candidate);
    Expect(prepared.order == completeOrder && prepared.states == expectedStates,
           "preparing the display order changed states indexed by tool mode");

    AnnotToolUiConfigCandidate hidden;
    hidden.order = {static_cast<ToolMode>(-1), ToolMode::Pan, ToolMode::Pan};
    hidden.states.fill(AnnotToolUiState::Hidden);
    auto selectable = hidden.states;
    selectable[static_cast<size_t>(ToolMode::Select)] = AnnotToolUiState::Enabled;
    const auto preparedHidden = PrepareAnnotToolUiConfig(hidden);
    Expect(preparedHidden.order == completeOrder && preparedHidden.states == selectable,
           "invalid or duplicate modes changed the default order tail or the one-enabled-tool fallback");

    const auto wrongTypes = ReadAnnotToolUiConfig(
        R"({"annotToolModeOrder":["pan",42],"annotToolModeState":"pan:hidden"})");
    Expect(wrongTypes.order.empty() && wrongTypes.states == defaults,
           "wrong array element or field type was accepted");

    std::string legacy = R"({
  "workspaceRoot": "workspace",
  "readonlyViewer": {"annotToolState": ["pan:on"], "sentinel":"keep $& ]"},
  "annotToolUiStructure": "expanded",
  "annotToolOrder": ["pan"],
  "annotToolState": ["pan:hide"]
})";
    const auto legacyCandidate = ReadAnnotToolUiConfig(legacy);
    Expect(legacyCandidate.order.empty() && legacyCandidate.states == defaults,
           "legacy fields affected the current annotation settings");
    Expect(UpdateAnnotToolUiSetupJson(legacy, expectedOrder, expectedStates) &&
               ValidateSetupJsonForWrite(legacy),
           "annotation update produced invalid setup JSON");
    Expect(legacy.find("\"readonlyViewer\": {\"annotToolState\": [\"pan:on\"], \"sentinel\":\"keep $& ]\"}") !=
               std::string::npos,
           "annotation update changed unrelated settings");
    Expect(CollectTopLevelJsonObjectKeys(legacy) ==
               std::set<std::string>{"workspaceRoot", "readonlyViewer", "annotToolModeOrder", "annotToolModeState"},
           "annotation update did not remove exactly the obsolete fields");
    const auto updated = ReadAnnotToolUiConfig(legacy);
    Expect(updated.order == expectedOrder && updated.states == expectedStates,
           "annotation settings did not round trip");
    const std::string saved = legacy;
    Expect(!UpdateAnnotToolUiSetupJson(legacy, expectedOrder, expectedStates) && legacy == saved,
           "unchanged annotation settings rewrote setup JSON");

    std::string compact = R"({"annotToolUiStructure":"expanded","workspaceRoot":"workspace","annotToolOrder":["pan"]})";
    Expect(UpdateAnnotToolUiSetupJson(compact, expectedOrder, expectedStates) &&
               ValidateSetupJsonForWrite(compact),
           "annotation migration left an extra comma in compact setup JSON");
}

int main(int argc, char** argv) {
    Expect(argc == 2, "mode required");
    const auto exeDir = CurrentExecutableDirectoryForSetup();
    Expect(exeDir.has_value(), "executable directory unavailable");
    const auto setup = ResolveSetupJsonPath(*exeDir);
    const auto dirs = FixtureDirs(*exeDir);
    const std::string mode = argv[1];
    if (mode == "write") {
        CheckAnnotToolUiConfig();
        const auto inside = setup_workspace_path::ForStorage(*exeDir, *exeDir / L"日本語 workspace");
        Expect(inside.relative && inside.path == L"日本語 workspace" && std::string_view(inside.Mode()) == "relative",
               "subdirectory spelling or stored path mode changed");
        const auto outside = setup_workspace_path::ForStorage(*exeDir, exeDir->parent_path() / L"separate");
        Expect(!outside.relative && outside.path.is_absolute() && std::string_view(outside.Mode()) == "absolute",
               "a path outside the executable directory must use absolute mode");
        const auto same = setup_workspace_path::ForStorage(*exeDir, *exeDir);
        Expect(same.relative && same.path == L".", "the executable directory uses dot-relative mode");
        const auto fallback = *exeDir / L"actual" / L"relocated";
        std::error_code fallbackCreationError;
        std::filesystem::create_directories(fallback, fallbackCreationError);
        Expect(!fallbackCreationError, "fallback fixture directory creation failed");
        Expect(setup_workspace_path::FindFallback(*exeDir, exeDir->parent_path() / L"missing" / L"relocated") == fallback,
               "a relocated workspace is still found by name beneath the executable");
        for (const auto& dir : dirs) {
            std::error_code error;
            std::filesystem::create_directories(dir, error);
            Expect(!error, "fixture directory creation failed");
        }
        std::string json = R"({"workspaceRoot":"workspace","readonlyViewer":{"sentinel":"keep $& ]"},"annotToolModeOrder":["select","pan"]})";
        const auto array = BuildSetupPathArrayJson(*exeDir, dirs);
        Expect(ReplaceOrInsertJsonArrayFieldAfter(json, "tempExternalLectureDirs", array, "workspaceRoot"), "insert failed");
        Expect(AtomicWriteSetupJsonIfValid(setup, json), "save failed");
        Expect(ParseJsonStringArrayField(json, "tempExternalLectureDirs").size() == dirs.size(), "array invalid");
        Expect(ValidateSetupJsonForWrite(R"({"workspaceRoot":"workspace","tempExternalLecturePriorities":[{"path":"x","priority":5000}]})"),
            "temporary priorities must remain a known setup field");
    } else if (mode == "read") {
        // Separate process: exercises the app's actual setup loader after restart.
        const auto loaded = LoadSetupTempExternalLectureDirs();
        Expect(loaded == dirs, "saved paths changed after restart");
        const auto priorities = LoadSetupTempExternalLecturePriorities();
        Expect(priorities.size() == dirs.size(), "legacy path priorities missing");
        Expect(priorities.at(lecture_priority::PathKey(dirs.front())) == 5000, "legacy first priority");
        const auto priorityBytes = R"({"tempExternalLecturePriorities":[{"path":"../external/notes","priority":5017}]})";
        const auto parsed = ReadTempPriorities(priorityBytes, *exeDir);
        Expect(parsed && parsed->size() == 1 && parsed->begin()->second == 5017, "explicit priority parse");
        Expect(!ReadTempPriorities(R"({"tempExternalLecturePriorities":[{"path":"x","priority":10000}]})", *exeDir),
            "out of range priority accepted");
        Expect(!ReadTempPriorities(R"({"tempExternalLecturePriorities":"invalid"})", *exeDir),
            "wrong priority container accepted");
        Expect(!ReadTempPriorities(R"({"tempExternalLecturePriorities":[{"path":"x","priority":1},{"path":"X","priority":2}]})", *exeDir),
            "duplicate path priority accepted");
    } else if (mode == "read-edited") {
        const std::vector<std::wstring> edited = {dirs.back(), dirs.front()};
        Expect(LoadSetupTempExternalLectureDirs() == edited,
               "manually reordered/removed paths changed after restart");
    } else if (mode == "update") {
        std::string json = ReadTextFileUtf8(setup);
        const std::string newRoot = WideToUTF8((exeDir->parent_path() / L"workspace ] $&" / L"授業").wstring());
        Expect(ReplaceOrInsertJsonStringField(json, "workspaceRoot", newRoot), "root replacement failed");
        Expect(ReplaceOrInsertJsonStringFieldAfter(json, "workspaceRootMode", "absolute", "workspaceRoot"), "mode insert failed");
        Expect(ParseJsonStringField(json, "workspaceRoot") == newRoot, "root escape roundtrip failed");
        auto shortened = dirs;
        shortened.pop_back();
        Expect(ReplaceOrInsertJsonArrayFieldAfter(json, "tempExternalLectureDirs", BuildSetupPathArrayJson(*exeDir, shortened), "workspaceRoot"), "remove path failed");
        Expect(ReplaceOrInsertJsonArrayFieldAfter(json, "tempExternalLectureDirs", BuildSetupPathArrayJson(*exeDir, dirs), "workspaceRoot"), "re-add path failed");
        Expect(!ReplaceOrInsertJsonArrayFieldAfter(json, "tempExternalLectureDirs", BuildSetupPathArrayJson(*exeDir, dirs), "workspaceRoot"), "identical update changed JSON");
        Expect(AtomicWriteSetupJsonIfValid(setup, json), "update save failed");
        // An escaped quote is legal JSON even though Windows disallows it in names.
        std::string quoted = R"({"workspaceRoot":"a\"b","annotToolModeOrder":["select"]})";
        Expect(ReplaceOrInsertJsonArrayFieldAfter(quoted, "tempExternalLectureDirs", "[\"a\\\"b\",\"c]d\"]", "workspaceRoot"), "escaped anchor insert failed");
        Expect(IsSyntacticallyValidJsonLite(quoted), "escaped anchor corrupted JSON");
        Expect(ParseJsonStringArrayField(quoted, "tempExternalLectureDirs") == std::vector<std::string>({"a\"b", "c]d"}), "escaped array decode failed");
        Expect(ParseJsonStringArrayField(R"({"tempExternalLectureDirs":["valid",42]})", "tempExternalLectureDirs").empty(), "partial malformed array accepted");
        Expect(BuildSetupPathArrayJson(*exeDir, {L"\\\\server\\share", L"\\\\?\\C:\\device"}) == "[]", "network/device paths persisted");
    } else if (mode == "strings") {
        std::string controls;
        for (int code = 0; code < 32; ++code) controls.push_back(static_cast<char>(code));
        const std::vector<std::string> values = {
            WideToUTF8(L"日本語 😀 { } [ ] $& $1"),
            "C:\\notes\\tab\\back", "quote\"and\\slash", "line\nnext\r\tend",
            std::string("zero\0one\x01two", 12), controls, "",
        };
        for (const auto& value : values) {
            const std::string quoted = "\"" + json_string::Escape(value) + "\"";
            std::string decoded = "unchanged";
            size_t cursor = 0;
            Expect(ParseJsonStringToken(quoted, &cursor, &decoded) && decoded == value && cursor == quoted.size(), "string roundtrip lost data");
            // The read-only viewer's writer uses Unicode escapes for controls.
            const std::string viewerJson = "{\"path\":\"" + EscapeJsonString(value) + "\"}";
            std::wstring loaded;
            Expect(JsonStringMember(viewerJson, "path", &loaded) && loaded == UTF8ToWide(value), "viewer string roundtrip failed");
        }
        const std::string escaped = R"({"workspaceRoot":"\u65e5\u672c\u8a9e \uD83D\uDE00"})";
        const std::string expected = WideToUTF8(L"日本語 😀");
        Expect(ParseJsonStringField(escaped, "workspaceRoot") == expected, "Unicode escapes were not decoded");
        const std::string boundary = R"("\u007f\u0080\u07ff\u0800\uffff\uD800\uDC00\uDBFF\uDFFF")";
        const std::wstring boundaryExpected = {0x7f, 0x80, 0x7ff, 0x800, 0xffff, 0xd800, 0xdc00, 0xdbff, 0xdfff};
        size_t boundaryPos = 0;
        std::string boundaryDecoded;
        Expect(ParseJsonStringToken(boundary, &boundaryPos, &boundaryDecoded) &&
               boundaryDecoded == WideToUTF8(boundaryExpected), "Unicode UTF-8 boundaries decoded incorrectly");
        const std::string imported = R"({"nested":{"classesDir":"wrong"},"classesDir":"\u65e5\u672c\u8a9e \\\"[]"})";
        Expect(ExtractSettingsJsonStringField(imported, "classesDir") == L"日本語 \\\"[]", "import path escapes or top-level lookup failed");
        std::wstring viewerValue;
        Expect(JsonStringMember(escaped, "workspaceRoot", &viewerValue) && viewerValue == L"日本語 😀", "viewer Unicode escapes rejected");
        std::string nested = R"({"readonlyViewer":{"workspaceRoot":"wrong"},"workspaceRoot":"right"})";
        Expect(ParseJsonStringField(nested, "workspaceRoot") == "right", "nested field shadowed root");
        std::string mismatch = R"({"other":"old","classesDir":"old"})";
        Expect(ReplaceOrInsertJsonStringField(mismatch, "classesDir", "new\\path") &&
               ParseJsonStringField(mismatch, "other") == "old" &&
               ParseJsonStringField(mismatch, "classesDir") == "new\\path", "class directory update changed unrelated content");
        for (const auto& invalid : {R"("\u12G4")", R"("\ud800")", R"("\udc00")", R"("\ud800\u0041")", "\"raw\nline\"", "\"unterminated"}) {
            size_t pos = 0;
            std::string output = "retained";
            Expect(!ParseJsonStringToken(invalid, &pos, &output) && pos == 0 && output == "retained", "invalid string partially changed output");
            Expect(!IsSyntacticallyValidJsonLite(std::string("{\"workspaceRoot\":") + invalid + "}"), "invalid string accepted as JSON");
            Expect(!IsSettingsJsonObjectSyntaxValid(std::string("{\"classesDir\":") + invalid + "}"), "invalid settings string accepted");
        }
        for (const char* number : {"0", "-0", "9", "-12.5", "6.02e23", "1E-2"}) {
            const std::string json = std::string("{\"number\":") + number + "}";
            Expect(IsSyntacticallyValidJsonLite(json) && IsSettingsJsonObjectSyntaxValid(json),
                   "valid JSON number rejected by setup or settings syntax");
        }
        for (const char* number : {"-", "+1", "01", "1.", "1e", "1e+", "-.1"}) {
            const std::string json = std::string("{\"number\":") + number + "}";
            Expect(!IsSyntacticallyValidJsonLite(json) && !IsSettingsJsonObjectSyntaxValid(json),
                   "invalid JSON number accepted by setup or settings syntax");
        }
        size_t numberPos = 0;
        Expect(!json_number_token::Skip("1e+", &numberPos) && numberPos == 0,
               "failed JSON number token changed the caller cursor");
        ThemeColors theme;
        theme.name = L"name \"quoted\" \\ { } ] 😀";
        theme.nameJp = L"日本語 \n\tテーマ";
        std::ostringstream themeJson;
        themeJson << "{\n";
        theme::WriteThemeObject(themeJson, "  ", theme);
        themeJson << "}\n";
        Expect(IsSyntacticallyValidJsonLite(themeJson.str()), "theme writer produced invalid JSON");
        Expect(ParseJsonStringField(themeJson.str(), "name") == WideToUTF8(theme.name) &&
               ParseJsonStringField(themeJson.str(), "name_jp") == WideToUTF8(theme.nameJp), "theme names lost data");
        const std::string metadata = "{\"verified\":[{\"file\":\"theme_00AA7B.json\",\"display\":\"" +
            json_string::Escape(WideToUTF8(theme.name)) + "\"}]}";
        const auto verified = theme::ParseVerifiedThemes(metadata);
        Expect(verified.size() == 1 && verified[0].displayName == theme.name, "theme cache dropped escaped/bracketed names");
        auto verifiedForWrite = verified;
        verifiedForWrite[0].sha256 = "edited \" cache value";
        const auto themeFile = *exeDir / L"theme_fixture.json";
        Expect(theme::WriteThemeConfig(themeFile, exeDir->wstring(), verified[0].file, verifiedForWrite),
               "theme configuration save failed");
        const auto cached = theme::ParseVerifiedThemes(ReadTextFileUtf8(themeFile));
        Expect(cached.size() == 1 && cached[0].displayName == theme.name &&
               cached[0].sha256 == verifiedForWrite[0].sha256, "theme metadata writer lost data");
        const auto originalThemeJson = ReadTextFileUtf8(themeFile);
        HANDLE themeLock = CreateFileW(themeFile.c_str(), GENERIC_READ, FILE_SHARE_READ,
                                       nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        Expect(themeLock != INVALID_HANDLE_VALUE, "theme lock fixture failed");
        std::string attemptedThemeJson;
        std::wstring themeError;
        const bool themeSaved = theme::WriteThemeConfig(themeFile, exeDir->wstring(), L"default",
                                                 verifiedForWrite, &themeError, &attemptedThemeJson);
        CloseHandle(themeLock);
        Expect(!themeSaved && !attemptedThemeJson.empty(),
               "failed theme write did not return the attempted content");
        Expect(ReadTextFileUtf8(themeFile) == originalThemeJson,
               "failed theme write damaged the original configuration");
    } else if (mode == "reject") {
        const auto before = ReadTextFileUtf8(setup);
        Expect(!AtomicWriteSetupJsonIfValid(setup, R"({"workspaceRoot":"C:\invalid\path"})"), "invalid JSON accepted");
        Expect(ReadTextFileUtf8(setup) == before, "invalid JSON damaged original");
        Expect(!AtomicWriteSetupJsonIfValid(setup, R"({"workspaceRoot":"workspace","futureField":true})"), "unknown field accepted");
        Expect(ReadTextFileUtf8(setup) == before, "unknown field damaged original");
        std::string replacement = before;
        Expect(ReplaceOrInsertJsonArrayField(replacement, "tempExternalLectureDirs", "[]"), "failure fixture unchanged");
        HANDLE locked = CreateFileW(setup.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        Expect(locked != INVALID_HANDLE_VALUE, "lock fixture failed");
        const bool saved = AtomicWriteSetupJsonIfValid(setup, replacement);
        CloseHandle(locked);
        Expect(!saved, "locked file incorrectly saved");
        Expect(ReadTextFileUtf8(setup) == before, "locked write damaged original");
    } else if (mode == "remove") {
        auto json = ReadTextFileUtf8(setup);
        Expect(ReplaceOrInsertJsonArrayFieldAfter(json, "tempExternalLectureDirs", "[]", "workspaceRoot"), "clear failed");
        Expect(AtomicWriteSetupJsonIfValid(setup, json), "clear save failed");
    } else if (mode == "empty") {
        Expect(LoadSetupTempExternalLectureDirs().empty(), "cleared paths returned after restart");
    } else if (mode == "recovery") {
        auto appDir = *exeDir / L"recovery 授業 😀";
        Expect(atomic_write::EnsureDirectoryExists(appDir), "recovery fixture failed");
        constexpr char originalBytes[] = "{unreadable original\0 bytes";
        const std::string original(originalBytes, sizeof(originalBytes) - 1);
        const auto readBytes = [](const std::filesystem::path& path) {
            std::string bytes;
            Expect(ReadFileBytesWin32(path, bytes), "recovery byte read failed");
            return bytes;
        };
        const auto exercise = [&](const std::filesystem::path& dir) {
            const auto source = dir / L"pdf_note_workspace_setup.json";
            const auto first = dir / L"pdf_note_workspace_setup.json.unreadable";
            const auto second = dir / L"pdf_note_workspace_setup.json.unreadable.1";
            Expect(atomic_write::AtomicWriteBytes(source, original.data(), original.size(), dir, nullptr), "source fixture failed");
            Expect(QuarantineCorruptSetupJson(dir, source) == first, "recovery did not rename beside exe");
            Expect(!PathExistsWin32(source) && readBytes(first) == original, "renamed bytes lost");
            Expect(!PathExistsWin32(dir / L"__pdf_note_workspace__"), "recovery created a directory");
            Expect(atomic_write::AtomicWriteBytes(source, "new broken", 10, dir, nullptr), "collision source fixture failed");
            Expect(QuarantineCorruptSetupJson(dir, source) == second, "collision did not select a new name");
            Expect(readBytes(first) == original && readBytes(second) == "new broken", "collision overwrote recovery data");
            Expect(QuarantineCorruptSetupJson(dir, source).empty(), "missing source accepted");
        };
        exercise(appDir);
        const auto source = appDir / L"pdf_note_workspace_setup.json";
        Expect(atomic_write::AtomicWriteBytes(source, original.data(), original.size(), appDir, nullptr), "locked source fixture failed");
        HANDLE locked = CreateFileW(source.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        Expect(locked != INVALID_HANDLE_VALUE, "recovery lock fixture failed");
        const auto blocked = QuarantineCorruptSetupJson(appDir, source);
        CloseHandle(locked);
        Expect(blocked.empty() && readBytes(source) == original, "rename failure damaged source");
        Expect(!PathExistsWin32(appDir / L"pdf_note_workspace_setup.json.unreadable.2"), "rename failure copied source");
        Expect(QuarantineCorruptSetupJson(*exeDir, source).empty(), "outside source accepted");
        Expect(QuarantineCorruptSetupJson(L"relative", source).empty(), "relative directory accepted");
        const auto directorySource = appDir / L"directory.json";
        Expect(atomic_write::EnsureDirectoryExists(directorySource), "directory source fixture failed");
        Expect(QuarantineCorruptSetupJson(appDir, directorySource).empty() && DirectoryExistsWin32(directorySource), "directory renamed as setup");
        for (int i = 0; i < 8; ++i) appDir /= L"long 授業 path_12345678901234567890";
        Expect(appDir.wstring().size() > 260 && atomic_write::EnsureDirectoryExists(appDir), "long path fixture failed");
        exercise(appDir);
    } else {
        Expect(false, "unknown mode");
    }
    return 0;
}

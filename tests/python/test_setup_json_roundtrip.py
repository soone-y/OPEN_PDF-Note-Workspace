"""Execute the production setup JSON helpers in an isolated Windows fixture."""
from __future__ import annotations

import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

REPO_ROOT = Path(__file__).resolve().parents[2]


def production_sections(core_source: str, setup_source: str) -> str:
    # Exact function boundaries: fail if production code moves, never test a copy.
    ranges = [
        ("static std::string ReadTextFileUtf8(const std::filesystem::path& p) {", "[[nodiscard]] static std::filesystem::path QuarantineCorruptSetupJson("),
        ("static bool SetupJsonHasUnknownTopLevelFields(", "static std::wstring SetupJsonAutoUpdateBlockedReason("),
        ("[[nodiscard]] static std::filesystem::path QuarantineCorruptSetupJson(", "static bool SetupJsonHasUnknownTopLevelFields("),
        ("static setup_json_policy::AutoUpdateDecision ResolveSetupJsonAutoUpdateDecision(", "static bool ReadExistingSetupJsonForAutoUpdate("),
        ("static std::filesystem::path ResolveSetupJsonPath(", "static bool WriteSetupJsonFile("),
        ("std::vector<std::wstring> LoadSetupTempExternalLectureDirs() {", "bool PersistSetupTempExternalLectureDirs("),
        ("static bool InsertJsonFieldAfterAnchor(", "bool PersistAnnotToolUiConfigToSetupJson("),
    ]
    sections = []
    for signature in ("std::string WideToUTF8(", "std::wstring UTF8ToWide("):
        assert core_source.count(signature) == 1, signature
        start = core_source.index(signature)
        end = core_source.index("\n}\n", start) + len("\n}\n")
        sections.append(core_source[start:end])
    for start, end in ranges:
        source = setup_source
        assert source.count(start) == 1, start
        first = source.index(start)
        last = source.index(end, first)
        sections.append(source[first:last])
    return "\n".join(sections)


class SetupJsonRoundTripTests(unittest.TestCase):
    def test_save_restart_update_and_original_retention(self) -> None:
        compiler = shutil.which("g++")
        if os.name != "nt" or not compiler:
            self.fail("Windows and g++ are required for the setup persistence regression")
        root = REPO_ROOT / "out/tests/setup_json"
        root.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=root, prefix="roundtrip_") as temporary:
            fixture = Path(temporary)
            app = fixture / "app"
            app.mkdir()
            generated = fixture / "production_setup_helpers.cpp"
            preamble = r'''
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <vector>
#include "core/atomic_write.h"
#include "core/annot_tool_ui_config.h"
#include "core/config_json_values.h"
#include "core/json_fields.h"
#include "core/save_operation_state.h"
#include "core/workspace_layout.h"
#include "diagnostics/normal_operations.h"
#include "core/text_encoding.h"
#include "core/utf8_file_read.h"
#include "core/json_string.h"
#include "core/json_number_token.h"
#include "core/theme_types.h"
#include "theme/theme_config_format.h"
#include "theme/theme_config_store.h"
#include "core/workspace_config.h"
#include "core/setup_json_policy.h"
#include "lecture_order/priority_policy.h"
#include "workspace/managed_config_write.h"
#include "workspace/setup_workspace_path.h"
WorkspaceConfig g_config;
static constexpr std::uint64_t kMaxSetupJsonBytes = 256ull * 1024ull;
using json_fields::CollectTopLevelJsonObjectKeys;
using json_fields::IsSyntacticallyValidJsonLite;
using json_fields::FindJsonFieldValueRange;
using json_fields::ParseJsonArrayElements;
using json_fields::ParseJsonStringArrayField;
using json_fields::ParseJsonStringField;
using json_fields::ParseJsonStringToken;
using json_fields::ParseJsonValueLite;
using json_fields::ReplaceOrInsertJsonArrayField;
using json_fields::SkipJsonWhitespace;
using config_json_values::ColorToHex;
using config_json_values::ParseJsonColorField;
using config_json_values::ParseJsonIntField;
using json_fields::ReplaceOrInsertJsonStringField;
'''
            source = (REPO_ROOT / "src/core/app_core.cpp").read_text(encoding="utf-8")
            setup_source = (REPO_ROOT / "src/workspace/setup_json_store.cpp").read_text(encoding="utf-8")
            importer = (REPO_ROOT / "src/workspace/workspace_config_io.cpp").read_text(encoding="utf-8")
            importer_helpers = importer[importer.index("static std::string TrimAsciiForSettingsBundle("):
                                        importer.index("static bool EquivalentSettingsPathText(")]
            viewer = (REPO_ROOT / "src/readonly_viewer/main.cpp").read_text(encoding="utf-8")
            viewer_helpers = viewer[viewer.index("std::string EscapeJsonString("):
                                    viewer.index("bool JsonBoolMember(")]
            checks = (REPO_ROOT / "tests/unit/setup_json_tests.cpp").read_text(encoding="utf-8")
            generated.write_text(preamble + production_sections(source, setup_source) + importer_helpers + viewer_helpers + checks, encoding="utf-8")
            executable = app / "setup_json_tests.exe"
            subprocess.run([
                compiler, "-std=c++17", "-Wall", "-Wextra", "-Werror",
                "-Wno-unused-function", "-static-libgcc", "-static-libstdc++",
                "-Isrc", str(generated), "src/core/json_fields.cpp",
                "src/core/config_json_values.cpp", "src/core/utf8_file_read.cpp",
                "src/core/save_operation_state.cpp",
                "src/workspace/setup_workspace_path.cpp", "src/workspace/managed_config_write.cpp",
                "src/core/annot_tool_ui_config.cpp", "src/core/annot_tool_definition.cpp", "src/theme/theme_config_format.cpp",
                "src/theme/theme_config_store.cpp",
                "-o", str(executable),
            ], cwd=REPO_ROOT, check=True, timeout=90)
            environment = dict(os.environ)
            environment["PATH"] = str(Path(compiler).parent) + os.pathsep + environment["PATH"]
            for mode in ("write", "read", "update", "read", "strings", "reject", "remove", "empty"):
                subprocess.run([str(executable), mode], env=environment, check=True, timeout=20)
                saved = json.loads((app / "pdf_note_workspace_setup.json").read_text(encoding="utf-8"))
                self.assertEqual(saved["readonlyViewer"], {"sentinel": "keep $& ]"})
                self.assertEqual(saved["annotToolModeOrder"], ["select", "pan"])
                if mode == "empty":
                    self.assertEqual(saved["tempExternalLectureDirs"], [])
                if mode == "strings":
                    theme = json.loads((app / "theme_fixture.json").read_text(encoding="utf-8"))
                    self.assertIn('"', theme["verified"][0]["display"])
                if mode == "write":
                    setup = app / "pdf_note_workspace_setup.json"
                    text = setup.read_text(encoding="utf-8")
                    path_lines = text.split('"tempExternalLectureDirs": [', 1)[1].splitlines()[1:]
                    # Every saved path is independently readable as a JSON string.
                    for line, path in zip(path_lines, saved["tempExternalLectureDirs"]):
                        self.assertEqual(json.loads(line.strip().removesuffix(",")), path)
                    self.assertGreaterEqual(len(path_lines), len(saved["tempExternalLectureDirs"]) + 1)
                    # Old single-line arrays and manually edited CRLF arrays both
                    # pass through the production startup loader.
                    setup.write_text(json.dumps(saved, ensure_ascii=False), encoding="utf-8")
                    subprocess.run([str(executable), "read"], env=environment, check=True, timeout=20)
                    edited = dict(saved)
                    paths = saved["tempExternalLectureDirs"]
                    edited["tempExternalLectureDirs"] = [paths[-1], paths[0]]
                    setup.write_text(json.dumps(edited, ensure_ascii=False, indent=2), encoding="utf-8", newline="\r\n")
                    subprocess.run([str(executable), "read-edited"], env=environment, check=True, timeout=20)
                    setup.write_text(text, encoding="utf-8")
            subprocess.run([str(executable), "recovery"], env=environment, check=True, timeout=20)


if __name__ == "__main__":
    unittest.main()

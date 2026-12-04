import json
from pathlib import Path
import tempfile
import unittest

import validate_codebase


ROOT = validate_codebase.REPO_ROOT


class UnityFragmentDeclarationTests(unittest.TestCase):
    def setUp(self):
        base = ROOT / "out/tests"
        base.mkdir(parents=True, exist_ok=True)
        self.temporary = tempfile.TemporaryDirectory(prefix="unity_fragments_", dir=base)
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.write("src/app/root.cpp", '#include "app/first.cppinc"\n')
        self.write("src/app/first.cppinc", '  #  include "nested.cppinc"\n')
        self.write("src/app/nested.cppinc", "int nested = 0;\n")
        self.fragments = {"src/app/root.cpp": ["app/first.cppinc", "app/nested.cppinc"]}
        self.roots = ["src/app/root.cpp"]
        self.build_sources = ["src/app/root.cpp"]

    def write(self, relative, text):
        path = self.root / relative
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8")

    def check(self, viewer_sources=(), automation_sources=()):
        manifest = {
            "BuildSourceFiles": self.build_sources,
            "ReadOnlyViewerSourceFiles": list(viewer_sources),
            "UiAutomationSourceFiles": list(automation_sources),
            "TranslationUnitDesign": {
                "UnityBuildFragments": self.fragments,
                "IntentionalUnityBuildRoots": self.roots,
            },
        }
        self.write("scripts/build/build_sources.json", json.dumps(manifest))
        return validate_codebase.find_unity_fragment_declaration_regressions(self.root)

    def assert_reports(self, needle):
        errors = self.check()
        self.assertTrue(any(needle in error for error in errors), errors)

    def test_repository_declarations_match_includes(self):
        self.assertEqual(validate_codebase.find_unity_fragment_declaration_regressions(), [])

    def test_matching_direct_and_nested_fragments_pass(self):
        self.assertEqual(self.check(), [])

    def test_undeclared_nested_fragment_fails(self):
        self.fragments["src/app/root.cpp"] = ["app/first.cppinc"]
        self.assert_reports("includes undeclared fragment app/nested.cppinc")

    def test_declared_fragment_that_is_not_included_fails(self):
        self.fragments["src/app/root.cpp"].append("app/operations.cppinc")
        self.assert_reports("declares fragment it does not include (app/operations.cppinc)")

    def test_undeclared_root_fails(self):
        self.write("src/other.cpp", '#include "app/other.cppinc"\n')
        self.write("src/app/other.cppinc", "int other = 0;\n")
        errors = self.check()
        self.assertTrue(any("src/other.cpp includes fragments but is not an IntentionalUnityBuildRoots" in e for e in errors), errors)
        self.assertTrue(any("UnityBuildFragments does not declare src/other.cpp" in e for e in errors), errors)

    def test_root_without_fragments_must_not_stay_declared(self):
        self.fragments["src/app/gone.cpp"] = []
        self.roots.append("src/app/gone.cpp")
        errors = self.check()
        self.assertTrue(any("declares src/app/gone.cpp, which includes no fragments" in e for e in errors), errors)
        self.assertTrue(any("lists src/app/gone.cpp, which includes no fragments" in e for e in errors), errors)

    def test_root_removed_from_build_list_fails(self):
        self.build_sources = []
        self.assert_reports("src/app/root.cpp includes fragments but is not in BuildSourceFiles, "
                            "ReadOnlyViewerSourceFiles or UiAutomationSourceFiles")

    def test_root_compiled_only_by_readonly_viewer_passes(self):
        self.build_sources = []
        self.assertEqual(self.check(viewer_sources=["src/app/root.cpp"]), [])

    def test_root_compiled_only_by_ui_automation_build_passes(self):
        self.build_sources = []
        self.assertEqual(self.check(automation_sources=["src/app/root.cpp"]), [])

    def test_include_inside_block_comment_is_not_counted(self):
        self.write("src/app/first.cppinc", '/* disabled\n#include "nested.cppinc"\n*/\n')
        self.assert_reports("declares fragment it does not include (app/nested.cppinc)")

    def test_include_after_line_comment_marker_is_not_counted(self):
        self.write("src/app/first.cppinc", '// #include "nested.cppinc"\n')
        self.assert_reports("declares fragment it does not include (app/nested.cppinc)")

    def test_include_inside_if_zero_is_not_counted(self):
        self.write("src/app/first.cppinc", '#if 0\n#if FEATURE\n#endif\n#include "nested.cppinc"\n#endif\n')
        self.assert_reports("declares fragment it does not include (app/nested.cppinc)")

    def test_else_branch_of_if_zero_is_counted(self):
        self.write("src/app/first.cppinc", '#if 0\nint unused = 0;\n#else\n#include "nested.cppinc"\n#endif\n')
        self.assertEqual(self.check(), [])

    def test_unevaluated_condition_is_counted(self):
        self.write("src/app/first.cppinc", '#ifdef FEATURE\n#include "nested.cppinc"\n#endif\n')
        self.assertEqual(self.check(), [])

    def test_comment_markers_inside_string_literals_are_kept(self):
        self.write("src/app/first.cppinc", 'const char* a = "/*";\nconst char* b = R"(*/ //)";\n#include "nested.cppinc"\n')
        self.assertEqual(self.check(), [])

    def test_block_comment_after_digit_separator_is_not_counted(self):
        self.write("src/app/first.cppinc", 'constexpr auto amount = 1\'000; /*\n#include "nested.cppinc"\n*/\n')
        self.assert_reports("declares fragment it does not include (app/nested.cppinc)")

    def test_include_inside_raw_string_body_is_not_counted(self):
        self.write("src/app/first.cppinc", 'auto demo = R"demo(\n#include "nested.cppinc"\n)demo";\n')
        self.assert_reports("declares fragment it does not include (app/nested.cppinc)")

    def test_if_zero_inside_raw_string_body_does_not_disable_later_include(self):
        self.write("src/app/first.cppinc", 'auto demo = LR"(\n#if 0\n)";\n#include "nested.cppinc"\n')
        self.assertEqual(self.check(), [])

    def test_prefixed_character_literal_is_not_a_digit_separator(self):
        self.write("src/app/first.cppinc", "wchar_t c = L'/'; /*\n#include \"nested.cppinc\"\n*/\n")
        self.assert_reports("declares fragment it does not include (app/nested.cppinc)")

    def test_header_that_includes_fragment_fails(self):
        self.write("src/app/shared.h", '#include "nested.cppinc"\n')
        self.assert_reports("src/app/shared.h: headers must not include .cppinc fragments")

    def test_fragment_compiled_by_two_roots_fails(self):
        self.write("src/second.cpp", '#include "app/nested.cppinc"\n')
        self.fragments["src/second.cpp"] = ["app/nested.cppinc"]
        self.roots.append("src/second.cpp")
        self.build_sources.append("src/second.cpp")
        self.assert_reports("src/app/nested.cppinc: fragment is compiled by more than one root")

    def test_orphan_fragment_fails(self):
        self.write("src/app/orphan.cppinc", "int orphan = 0;\n")
        self.assert_reports("src/app/orphan.cppinc: fragment is not included by any translation unit")

    def test_missing_included_fragment_fails(self):
        self.write("src/app/nested.cppinc", '#include "missing.cppinc"\n')
        self.assert_reports("src/app/nested.cppinc: included fragment not found (missing.cppinc)")


if __name__ == "__main__":
    unittest.main()

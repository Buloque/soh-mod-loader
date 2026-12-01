from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[1]
PLUGIN = (ROOT / "plugins" / "03_VanillaMouseKeyboard.cpp").read_text(encoding="utf-8")
BRIDGE_H = (ROOT / "plugins" / "vanilla_runtime_bridge.h").read_text(encoding="utf-8")
BRIDGE_CPP = (ROOT / "plugins" / "vanilla_runtime_bridge.cpp").read_text(encoding="utf-8")
CMAKE = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
DOC = (ROOT / "docs" / "VANILLA_MOUSE_KEYBOARD_PORT.md").read_text(encoding="utf-8")
PHASE6_TOOL = (ROOT / "tools" / "derive_runtime_candidates.py").read_text(encoding="utf-8")


class VanillaMouseKeyboardStructureTests(unittest.TestCase):
    def test_plugin_exports_contract(self):
        self.assertIn('extern "C" __declspec(dllexport) bool SohPluginInitialize', PLUGIN)
        self.assertIn('extern "C" __declspec(dllexport) void SohPluginShutdown', PLUGIN)
        self.assertIn("SOH_PLUGIN_API_VERSION", PLUGIN)
        self.assertIn("context->log", PLUGIN)

    def test_plugin_is_read_only_at_this_stage(self):
        for forbidden in ("SendInput", "PostMessage", "SendMessage", "SetCursorPos", "PlayState", "Input*", "SetWindowLongPtr", "CreateThread"):
            with self.subTest(forbidden=forbidden):
                self.assertNotIn(forbidden, PLUGIN)
        self.assertIn("stage 5 shadow-observer mode", PLUGIN)
        self.assertIn("hooks=none", PLUGIN)
        self.assertIn("no_game_input_mutation", PLUGIN)

    def test_bridge_has_fingerprint_and_safe_scanner(self):
        for symbol in (
            "ModuleFingerprint", "SignaturePattern", "RuntimeBridgeReport", "GetModuleFileNameW",
            "IMAGE_NT_HEADERS64", "IMAGE_SCN_MEM_EXECUTE", "VirtualQuery", "supported_build",
            "pe_timestamp", "PrepareShadowObserver", "FormatShadowObserver",
            "play_update", "input_update", "game_state_main", "runtime_bridge_ready",
        ):
            with self.subTest(symbol=symbol):
                self.assertIn(symbol, BRIDGE_H + BRIDGE_CPP + PLUGIN)
        self.assertEqual(BRIDGE_CPP.count("{"), BRIDGE_CPP.count("}"))

    def test_build_signatures_are_disabled_until_reviewed(self):
        self.assertIn('{"play_update", "", "", false}', BRIDGE_CPP)
        self.assertIn('{"input_update", "", "", false}', BRIDGE_CPP)
        self.assertIn('{"game_state_main", "", "", false}', BRIDGE_CPP)
        self.assertIn("IsReviewedBuild", BRIDGE_CPP)
        self.assertIn("reviewed_shadow_signatures_missing", BRIDGE_CPP)

    def test_cmake_target_and_package_dependency(self):
        self.assertIn("add_library(vanilla_mouse_keyboard_plugin SHARED", CMAKE)
        self.assertIn("plugins/03_VanillaMouseKeyboard.cpp", CMAKE)
        self.assertIn("plugins/vanilla_runtime_bridge.cpp", CMAKE)
        self.assertIn('OUTPUT_NAME "03_VanillaMouseKeyboard"', CMAKE)
        self.assertIn("vanilla_mouse_keyboard_plugin", CMAKE)
        self.assertIn("DEPENDS version_proxy hello_plugin input_diagnostic_plugin vanilla_mouse_keyboard_plugin", CMAKE)

    def test_documentation_declares_scope_and_next_step(self):
        for text in (
            "somente leitura", "runtime_bridge_ready=false", "play_update", "input_update",
            "não instala hooks", "modo shadow", "Input", "fingerprint",
        ):
            with self.subTest(text=text):
                self.assertIn(text, DOC)

    def test_phase6_candidate_tool_is_offline_and_review_gated(self):
        for text in (
            "offline",
            "reviewed=false",
            "no_hooks",
            "no_input_mutation",
            "X86_REG_RIP",
        ):
            with self.subTest(text=text):
                self.assertIn(text, PHASE6_TOOL)
        self.assertIn('"runtime_enabled": False', PHASE6_TOOL)
        self.assertIn("Etapa 6 implementada", DOC)


if __name__ == "__main__":
    unittest.main(verbosity=2)

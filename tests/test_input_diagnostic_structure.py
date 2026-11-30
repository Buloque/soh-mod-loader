from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[1]
SOURCE = (ROOT / "plugins" / "02_InputDiagnostic.cpp").read_text(encoding="utf-8")
CMAKE = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
DOC = (ROOT / "docs" / "INPUT_DIAGNOSTIC.md").read_text(encoding="utf-8")


class InputDiagnosticStructureTests(unittest.TestCase):
    def test_source_is_complete_and_balanced(self):
        self.assertGreater(len(SOURCE), 10_000)
        self.assertEqual(SOURCE.count("{"), SOURCE.count("}"))
        self.assertIn('#include "soh_plugin_api.h"', SOURCE)
        self.assertIn("namespace {", SOURCE)
        self.assertIn("} // namespace", SOURCE)

    def test_plugin_exports_contract(self):
        self.assertIn('extern "C" __declspec(dllexport) bool SohPluginInitialize', SOURCE)
        self.assertIn('extern "C" __declspec(dllexport) void SohPluginShutdown', SOURCE)
        self.assertIn("context->api_version != SOH_PLUGIN_API_VERSION", SOURCE)
        self.assertIn("context->log", SOURCE)

    def test_required_input_events_are_observed(self):
        required = (
            "WM_KEYDOWN", "WM_KEYUP", "WM_SYSKEYDOWN", "WM_SYSKEYUP",
            "WM_CHAR", "WM_SYSCHAR", "WM_MOUSEMOVE", "WM_LBUTTONDOWN",
            "WM_LBUTTONUP", "WM_RBUTTONDOWN", "WM_RBUTTONUP",
            "WM_MBUTTONDOWN", "WM_MBUTTONUP", "WM_MOUSEWHEEL",
            "WM_MOUSEHWHEEL", "WM_SETFOCUS", "WM_KILLFOCUS",
            "WM_CAPTURECHANGED", "WM_CANCELMODE", "WM_DPICHANGED",
            "WM_SIZE", "WM_WINDOWPOSCHANGED", "WM_DISPLAYCHANGE",
            "WM_ENTERSIZEMOVE", "WM_EXITSIZEMOVE", "WM_INPUT",
        )
        for symbol in required:
            with self.subTest(symbol=symbol):
                self.assertIn(symbol, SOURCE)

    def test_dxgi_and_dpi_path_exists(self):
        for symbol in (
            "IDXGISwapChain", "GetDesc", "OutputWindow", "D3D11CreateDeviceAndSwapChain",
            "GetDpiForWindow", "GetDpiForSystem", "dpi_probe", "wm_dpichanged",
            "GetRawInputData", "RAWINPUT", "raw_input_mouse", "raw_input_keyboard",
            "window_candidate_rejected", "window_detached", "stuck_key_candidate",
            "session_summary", "RecordFocus",
        ):
            with self.subTest(symbol=symbol):
                self.assertIn(symbol, SOURCE)

    def test_original_paths_are_restored(self):
        self.assertIn("SetWindowLongPtrW(old_window, GWLP_WNDPROC", SOURCE)
        self.assertIn("DetachWindow(\"shutdown\");", SOURCE)
        self.assertIn("UninstallPresentHook();", SOURCE)
        self.assertIn("VirtualFree(g_trampoline", SOURCE)
        self.assertIn("std::memcpy(g_present_target, g_saved_present_bytes.data()", SOURCE)
        self.assertIn("g_original_present(swap_chain, sync_interval, flags)", SOURCE)

    def test_plugin_is_observational_only(self):
        forbidden = ("SendInput", "PostMessage", "SendMessage", "SetCursorPos", "PlayState", "Input*", "Input ")
        for symbol in forbidden:
            with self.subTest(symbol=symbol):
                self.assertNotIn(symbol, SOURCE)
        self.assertIn('S("scope", "diagnostic_only")', SOURCE)
        self.assertIn('S("behavior", "no_game_input_mutation")', SOURCE)
        self.assertIn("g_present_wait_logged", SOURCE)

    def test_cmake_target_and_dependencies(self):
        self.assertIn("add_library(input_diagnostic_plugin SHARED", CMAKE)
        self.assertIn("plugins/02_InputDiagnostic.cpp", CMAKE)
        self.assertIn('OUTPUT_NAME "02_InputDiagnostic"', CMAKE)
        self.assertIn("DEPENDS version_proxy hello_plugin input_diagnostic_plugin", CMAKE)
        for library in ("d3d11", "dxgi", "user32", "shcore"):
            self.assertIn(f"    {library}", CMAKE)

    def test_documentation_mentions_log_and_scope(self):
        for text in ("input-diagnostic.jsonl", "WM_KEYDOWN", "WM_DPICHANGED", "raw_input_mouse", "window_candidate_rejected", "stuck_key_candidate", "não injeta", "shutdown"):
            with self.subTest(text=text):
                self.assertIn(text, DOC)


if __name__ == "__main__":
    unittest.main(verbosity=2)

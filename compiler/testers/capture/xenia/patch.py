#!/usr/bin/env python3
"""Add an opt-in Windows D3D12 capture path to an owned Xenia source copy."""
from pathlib import Path
import sys

if len(sys.argv) != 2:
    raise SystemExit('usage: patch.py OWNED_XENIA_SOURCE')
root = Path(sys.argv[1]) / 'src/xenia'

def patch(path, replacements):
    p = root / path
    text = p.read_text(encoding='utf-8')
    for old, new in replacements:
        if text.count(old) != 1:
            raise SystemExit(f'{path} is stale or already patched')
        text = text.replace(old, new)
    p.write_text(text, encoding='utf-8')

patch('ui/windowed_app_main_win.cc', [
    ('int WINAPI wWinMain(HINSTANCE hinstance, HINSTANCE hinstance_prev,', 'static LONG WINAPI keel_capture_exception(_EXCEPTION_POINTERS*) { return EXCEPTION_EXECUTE_HANDLER; }\n\nint WINAPI wWinMain(HINSTANCE hinstance, HINSTANCE hinstance_prev,'),
    ('  SetUnhandledExceptionFilter(_UnhandledExceptionFilter);', '  SetUnhandledExceptionFilter(std::getenv("KEEL_XENIA_FRAMES") ? keel_capture_exception : _UnhandledExceptionFilter);'),
    ('    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) {', '    if (FAILED(CoInitializeEx(nullptr, std::getenv("KEEL_XENIA_FRAMES") ? COINIT_MULTITHREADED : COINIT_APARTMENTTHREADED))) {')])
patch('base/system_win.cc', [
    ('#include <map>', '#include <cstdio>\n#include <cstdlib>\n#include <map>'),
    ('void ShowSimpleMessageBox(SimpleMessageBoxType type,\n                          const std::string_view message) {', 'void ShowSimpleMessageBox(SimpleMessageBoxType type,\n                          const std::string_view message) {\n  if (std::getenv("KEEL_XENIA_FRAMES")) {\n    std::fprintf(stderr, "%.*s\\n", int(message.size()), message.data());\n    return;\n  }')])
patch('gpu/d3d12/d3d12_graphics_system.cc', [
    ('#include \"xenia/gpu/d3d12/d3d12_graphics_system.h\"', '#include <cstdlib>\n#include \"xenia/gpu/d3d12/d3d12_graphics_system.h\"'),
    ('  provider_ = xe::ui::d3d12::D3D12Provider::Create();', '  provider_ = xe::ui::d3d12::D3D12Provider::Create();\n  if (!provider_ && std::getenv(\"KEEL_XENIA_FRAMES\")) return X_STATUS_UNSUCCESSFUL;')])
patch('ui/windowed_app_context_win.cc', [
    ('bool Win32WindowedAppContext::Initialize() {', 'bool Win32WindowedAppContext::Initialize() {\n  if (std::getenv("KEEL_XENIA_FRAMES")) return true;')])
patch('gpu/graphics_system.cc', [
    ('#include \"xenia/gpu/graphics_system.h\"', '#include <cstdlib>\n#include \"xenia/gpu/graphics_system.h\"'),
    ('  // Create command processor. This will spin up a thread to process all', '  if (std::getenv("KEEL_XENIA_FRAMES") && !presenter_) return X_STATUS_UNSUCCESSFUL;\n\n  // Create command processor. This will spin up a thread to process all')])
patch('emulator.cc', [
    ('#include <ranges>', '#include <cstdlib>\n#include <ranges>'),
    ('  imgui_drawer_->LoadInputSystem(input_system_.get());', '  if (imgui_drawer_) imgui_drawer_->LoadInputSystem(input_system_.get());'),
    ('      display_window_ != nullptr);', '      display_window_ != nullptr || std::getenv("KEEL_XENIA_FRAMES") != nullptr);'),
    ('  assert_true(display_window_->app_context().IsInUIThread());', '  if (display_window_) assert_true(display_window_->app_context().IsInUIThread());'),
    ('  display_window_->SetIcon(nullptr, 0);', '  if (display_window_) display_window_->SetIcon(nullptr, 0);'),
    ('        display_window_->SetIcon(icon_block.data(), icon_block.size());', '        if (display_window_) display_window_->SetIcon(icon_block.data(), icon_block.size());')])
patch('app/xenia_main.cc', [
    ('#include "xenia/app/emulator_window.h"', '#include <cstdlib>\n#include "xenia/app/emulator_window.h"'),
    ('  // Determine window size based on user setting.', '''  if (std::getenv("KEEL_XENIA_FRAMES")) {
    const wchar_t* rom = _wgetenv(L"KEEL_XENIA_ROM");
    if (!rom) std::_Exit(2);
    std::thread([this, rom]() {
      X_STATUS result = emulator_->Setup(nullptr, nullptr, true, nullptr,
                                        CreateGraphicsSystem, CreateInputDrivers);
      if (XFAILED(result)) std::_Exit(3);
      result = emulator_->LaunchPath(std::filesystem::path(rom));
      if (XFAILED(result)) std::_Exit(4);
    }).detach();
    return true;
  }

  // Determine window size based on user setting.''')])
header = Path(__file__).with_name('capture-hook.h').read_text()
anchor = '''  // End the frame even if did not present for any reason (the image refresher
  // was not called), to prevent leaking per-frame resources.
  EndSubmission(true);'''
patch('gpu/d3d12/d3d12_command_processor.cc', [
    ('#include <cstring>', '#include <cstring>\n#include <cstdlib>\n#include <filesystem>\n#include <fstream>'),
    ('  presenter->RefreshGuestOutput(', '  const bool keel_refreshed = presenter->RefreshGuestOutput('),
    (anchor, anchor + '\n' + header)])

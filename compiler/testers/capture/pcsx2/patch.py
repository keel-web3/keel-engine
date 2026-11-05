#!/usr/bin/env python3
"""Patch an owned PCSX2 GS runner to capture a live VM."""
from pathlib import Path
import sys

if len(sys.argv) != 2:
    raise SystemExit('usage: patch.py OWNED_PCSX2_SOURCE')
p = Path(sys.argv[1]) / 'pcsx2-gsrunner/Main.cpp'
s = p.read_text()

def replace(old, new):
    global s
    if s.count(old) != 1:
        raise SystemExit('source is stale or already patched')
    s = s.replace(old, new)

replace('\tVMManager::SetDefaultSettings(si, true, true, true, true, true);', '''\tVMManager::SetDefaultSettings(si, true, true, true, true, true);
\tif (const char* bios = std::getenv("KEEL_PS2_BIOS_DIR")) {
\t\tsi.SetStringValue("Folders", "Bios", bios);
\t\tsi.SetStringValue("Filenames", "BIOS", "ps2-bios.bin");
\t}''')
replace('if (!VMManager::IsGSDumpFileName(params.filename))', 'if (!std::getenv("KEEL_PS2_FRAMES") && !VMManager::IsGSDumpFileName(params.filename))')
replace('GSDumpReplayer::SetIsDumpRunner(true);', 'GSDumpReplayer::SetIsDumpRunner(!std::getenv("KEEL_PS2_FRAMES"));')
replace('s_settings_interface.SetStringValue("SPU2/Output", "OutputModule", "nullout");', 's_settings_interface.SetStringValue("SPU2/Output", "Backend", "Null");')
replace('\ts_settings_interface.SetIntValue("EmuCore/GS", "ScreenshotFormat", static_cast<int>(GSScreenshotFormat::PNG));', '''\ts_settings_interface.SetIntValue("EmuCore/GS", "ScreenshotFormat", static_cast<int>(GSScreenshotFormat::PNG));
\tif (std::getenv("KEEL_PS2_FRAMES"))
\t\ts_settings_interface.SetIntValue("EmuCore/GS", "ScreenshotSize", static_cast<int>(GSScreenshotSize::InternalResolutionUncorrected));''')
replace('void Host::BeginPresentFrame()\n{', '''void Host::BeginPresentFrame()
{
\tif (const char* frames = std::getenv("KEEL_PS2_FRAMES")) {
\t\tstatic const char* next = frames;
\t\tstatic unsigned long tick = 0, last = 0;
\t\tstatic unsigned long long pixels = 0;
\t\tstatic bool complete = false;
\t\tif (complete) {
\t\t\tif (tick++ >= last + 3) VMManager::SetState(VMState::Stopping);
\t\t\treturn;
\t\t}
\t\tGSTexture* current = g_gs_device->GetCurrent();
\t\tif (!current || current->GetWidth() < 1 || current->GetHeight() < 1) return;
\t\tchar* end;
\t\tconst unsigned long wanted = std::strtoul(next, &end, 10);
\t\tif (end == next || (*end && *end != ',')) std::_Exit(3);
\t\tif (tick++ != wanted) return;
\t\tconst char* dir = std::getenv("KEEL_PS2_OUT");
\t\tif (!dir || current->GetWidth() > 4096 || current->GetHeight() > 4096) std::_Exit(3);
\t\tpixels += static_cast<unsigned long long>(current->GetWidth()) * current->GetHeight();
\t\tif (pixels > 268435456ULL) std::_Exit(3);
\t\tGSJoinSnapshotThreads();
\t\tGSQueueSnapshot(fmt::format("{}/frame-{}.png", dir, wanted));
\t\tif (*end == ',') next = end + 1;
\t\telse { complete = true; last = wanted; }
\t\treturn;
\t}''')
p.write_text(s)

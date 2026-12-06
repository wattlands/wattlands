"""Imports the menu and ride music (56.3) as a looping SoundWave into /Game/Music.

The source is tracked in Assets/Music (RawAssets/ and Content/ are generated and not in git). Unreal does not
read .m4a/Opus, so ffmpeg first writes a 48 kHz stereo WAV into RawAssets/Music.
Usage (headless, also called by Scripts/build_all.sh):
  UnrealEditor-Cmd Wattlands.uproject -ExecutePythonScript=Scripts/import_music.py -unattended -nullrhi
"""
import os
import shutil
import subprocess

import unreal

PROJECT = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
SOURCE = os.path.join(PROJECT, "Assets", "Music", "Wattlands_intro.m4a")
WAV = os.path.join(PROJECT, "RawAssets", "Music", "wattlands_intro.wav")
DEST = "/Game/Music"
ASSET = DEST + "/wattlands_intro"

UASSET = os.path.join(PROJECT, "Content", "Music", "wattlands_intro.uasset")


def main():
    os.makedirs(os.path.dirname(WAV), exist_ok=True)
    if not os.path.exists(WAV) or os.path.getmtime(WAV) < os.path.getmtime(SOURCE):
        if not shutil.which("ffmpeg"):
            raise RuntimeError("WL music: ffmpeg is missing (brew install ffmpeg / winget install ffmpeg), the game stays without music")
        subprocess.run(["ffmpeg", "-hide_banner", "-loglevel", "error", "-y", "-i", SOURCE,
                        "-ar", "48000", "-ac", "2", "-c:a", "pcm_s16le", WAV], check=True)

    if os.path.exists(UASSET) and os.path.getmtime(UASSET) >= os.path.getmtime(WAV):
        unreal.log("WL music: %s is up to date" % ASSET)
        return

    task = unreal.AssetImportTask()
    task.filename = WAV
    task.destination_path = DEST
    task.automated = True
    task.replace_existing = True
    task.save = False
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])

    wave = unreal.EditorAssetLibrary.load_asset(ASSET)
    if not wave:
        raise RuntimeError("WL music: import of %s failed" % WAV)
    wave.set_editor_property("looping", True)  # the loop runs in the menu and on the ride
    # At 0 % the sound goes virtual; "play when silent" keeps its place, so turning it up does not restart it
    wave.set_editor_property("virtualization_mode", unreal.VirtualizationMode.PLAY_WHEN_SILENT)
    unreal.EditorAssetLibrary.save_asset(ASSET, only_if_is_dirty=False)
    unreal.log("WL music: %s imported, %.1f s, looping" % (ASSET, wave.get_editor_property("duration")))


main()
unreal.log("WL music done")  # 92.10: build_all.sh checks this marker instead of trusting the exit code

"""Imports the menu and ride music (56.3) and the ambient loops of the worlds (108.1) as looping SoundWaves.

The sources are tracked in Assets/Music and Assets/Ambience (Content/ is generated and not in git), the loops come
from Scripts/make_ambience.py. Unreal does not read .m4a/.opus, so ffmpeg first writes a 48 kHz WAV into a
temporary folder. What is up to date is skipped.
Usage (headless, also called by Scripts/build_all.sh):
  UnrealEditor-Cmd Wattlands.uproject -ExecutePythonScript=Scripts/import_music.py -unattended -nullrhi
"""
import glob
import os
import shutil
import subprocess
import tempfile

import unreal

PROJECT = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())


def import_loop(source, folder, name):
    """source -> looping SoundWave /Game/<folder>/<name>; the channels stay as they are (places are mono)."""
    asset = "/Game/%s/%s" % (folder, name)
    uasset = os.path.join(PROJECT, "Content", folder, name + ".uasset")
    if os.path.exists(uasset) and os.path.getmtime(uasset) >= os.path.getmtime(source):
        unreal.log("WL music: %s is up to date" % asset)
        return
    with tempfile.TemporaryDirectory(prefix="wl_music_") as tmp:
        wav = os.path.join(tmp, name + ".wav")
        subprocess.run(["ffmpeg", "-hide_banner", "-loglevel", "error", "-y", "-i", source,
                        "-ar", "48000", "-c:a", "pcm_s16le", wav], check=True)
        task = unreal.AssetImportTask()
        task.filename = wav
        task.destination_path = "/Game/" + folder
        task.automated = True
        task.replace_existing = True
        task.save = False
        unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    wave = unreal.EditorAssetLibrary.load_asset(asset) if task.get_editor_property("imported_object_paths") else None
    if not wave:
        unreal.log_error("WL import failed: %s" % source)
        return
    wave.set_editor_property("looping", True)
    # At 0 % the sound goes virtual; "play when silent" keeps its place, so turning it up does not restart it
    wave.set_editor_property("virtualization_mode", unreal.VirtualizationMode.PLAY_WHEN_SILENT)
    unreal.EditorAssetLibrary.save_asset(asset, only_if_is_dirty=False)
    unreal.log("WL music: %s imported, %.1f s, %d channel(s), looping"
               % (asset, wave.get_editor_property("duration"), wave.get_editor_property("num_channels")))


def main():
    if not shutil.which("ffmpeg"):
        raise RuntimeError("WL music: ffmpeg is missing (brew install ffmpeg / winget install ffmpeg), the game stays without music and ambience")
    import_loop(os.path.join(PROJECT, "Assets", "Music", "Wattlands_intro.m4a"), "Music", "wattlands_intro")
    for source in sorted(glob.glob(os.path.join(PROJECT, "Assets", "Ambience", "*.opus"))):
        import_loop(source, "Ambience", os.path.splitext(os.path.basename(source))[0])


main()
unreal.log("WL music done")  # 92.10: build_all.sh checks this marker instead of trusting the exit code

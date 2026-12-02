// Where the program's own files are at run time. A build finds them in the source tree; an
// installed copy (docs/building.md, "Packages") carries them with the program, so it runs from any
// folder, on a computer without the source.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace oi {

/// The folder holding the running program (symlinks resolved), e.g. OpenIris2.app/Contents/MacOS;
/// empty if the system can't say.
[[nodiscard]] std::filesystem::path program_folder();

/// The folders that may hold the learned models (each with subfolders such as mediapipe or
/// saccadejs), in the order to try (PLUGINS-SPEC 17.6):
///   1. $OPENIRIS_MODELS, if set;
///   2. the copy installed with the program: OpenIris2.app/Contents/Resources/models on macOS,
///      models next to the program on Windows, ../share/openiris2/models on Linux;
///   3. models in each plugins folder (plugin_folders()), so a plugin added by a user brings its
///      models next to it;
///   4. ./models;
///   5. the source tree's models folder, where it was built (useful only on that computer).
/// The one lookup for every plugin's models.
[[nodiscard]] std::vector<std::filesystem::path> model_folders();

/// The folders that may hold eye model databases (JSON files of populations, PLUGINS-SPEC 8.5.4), in the order to try: the same
/// places as the models', under `populations`: $OPENIRIS_POPULATIONS; the installed copy; each plugins folder's; ./populations;
/// the source tree's, where it was built. Every file found adds its populations; the first of a name wins.
[[nodiscard]] std::vector<std::filesystem::path> population_folders();

/// The folders plugins are loaded from, in the order to try (PLUGINS-SPEC 17.5); the first copy of
/// a plugin wins:
///   1. $OPENIRIS_PLUGINS, if set: folders separated by ':' (';' on Windows);
///   2. with the program: plugins next to it (the build's bin/plugins); on macOS, inside the app
///      (OpenIris2.app/Contents/PlugIns) and plugins next to OpenIris2.app; on Linux, installed,
///      ../lib/openiris2/plugins;
///   3. the user's plugins folder (user_plugin_folder()), unless $OPENIRIS_NO_USER_PLUGINS is set:
///      the tests set it, so what a computer has installed never changes their results
///      (PLUGINS-SPEC 22.3).
/// Folders that don't exist are listed too: the log says where plugins were looked for.
[[nodiscard]] std::vector<std::filesystem::path> plugin_folders();

/// Where a user adds plugins to an installed copy: ~/Library/Application Support/OpenIris2/plugins
/// on macOS, %LOCALAPPDATA%\OpenIris2\plugins on Windows, $XDG_DATA_HOME/openiris2/plugins (or
/// ~/.local/share/openiris2/plugins) on Linux. Empty if the system gives no home folder.
[[nodiscard]] std::filesystem::path user_plugin_folder();

/// The per-user folder for what's chosen on this computer, not in any profile: the app's
/// preferences, which plugins are on (plugins_file(), plugin_loader.hpp), the cameras' rigs
/// (rigs_file(), rig.hpp). $OPENIRIS_PREFERENCES, when set, comes first (the tests use their own).
/// ~/Library/Application Support/OpenIris2 on macOS, %APPDATA%\\OpenIris2 on Windows,
/// $XDG_CONFIG_HOME/OpenIris2 (or ~/.config/OpenIris2) on Linux. Empty if the system gives no home
/// folder.
[[nodiscard]] std::filesystem::path preferences_folder();

/// Where recordings, profiles and logs go unless set otherwise (SPEC 19.1): ~/OpenIris2
/// (%USERPROFILE%\\OpenIris2 on Windows), a folder no cloud service syncs by default. A computer
/// whose ~/Documents/OpenIris2 already holds sessions or profiles keeps using it (nothing is
/// moved), unless ~/OpenIris2 exists too. $OPENIRIS_DATA, when set, comes first (the tests use a
/// temporary folder so).
[[nodiscard]] std::filesystem::path default_data_folder();
/// ~/OpenIris2 (%USERPROFILE%\\OpenIris2 on Windows): the data folder recommended, whatever
/// default_data_folder() kept.
[[nodiscard]] std::filesystem::path recommended_data_folder();

/// The cloud service that syncs `folder` ("iCloud Drive", "OneDrive", "Dropbox"…), or empty. Large
/// recordings in a synced folder get uploaded, and may be removed from the disk until opened.
/// macOS: the folder or one above it is a File Provider domain (com.apple.file-provider-domain-id);
/// Windows: it's inside the folder OneDrive names ($OneDrive). Linux: always empty.
[[nodiscard]] std::string cloud_sync_of(const std::filesystem::path& folder);

/// The drive `folder` is on when it's connected by USB: its name ("WD My Passport 264F"), or "a
/// USB drive" when it gives none; empty for an internal drive or one that can't tell. With USB
/// cameras it shares their bus, and at high frame rates its writes stall now and then: the
/// recording falls behind and frames are lost (two cameras at 500 Hz: lost onto a USB drive, none
/// onto the internal one). Windows only (the drive's bus type); elsewhere always empty, for now.
[[nodiscard]] std::string usb_drive_of(const std::filesystem::path& folder);

/// Bytes free on the drive `folder` is on (the nearest folder above it that exists, if it doesn't
/// yet), for this user; negative if that can't be told.
[[nodiscard]] double disk_free_bytes(const std::filesystem::path& folder);

/// How fast the drive `folder` is on takes data: writes `bytes` to a temporary file there (in the
/// nearest folder above it that exists), straight to the disk, not into the system's cache, then
/// deletes it. Bytes per second; 0 if it can't write there.
[[nodiscard]] double measure_write_speed(const std::filesystem::path& folder, std::size_t bytes = std::size_t{64} << 20);

}  // namespace oi

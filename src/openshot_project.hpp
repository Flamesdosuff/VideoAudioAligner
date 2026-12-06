#pragma once

#include "json_value.hpp"
#include "types.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace vaa {

struct OpenShotSyncOptions {
    // If false (default), quantize clip position/start to 1 ms (0.001 s).
    // If true, snap position/start to the OpenShot project's exact FPS frame grid.
    bool snap_to_fps = false;

    // If matched inputsvideos files are imported in "files" but not yet placed in "clips"
    // (e.g., freshly created project with imported media), insert them onto timeline tracks.
    bool insert_unplaced_files = true;

    // Create a <project>.osp.bak safety backup before saving changes.
    bool create_backup = true;
};

struct OpenShotMatchedAsset {
    std::string role;          // "primary" or "secondary"
    std::string filename;
    std::string osp_path_str;  // raw "path" string inside the .osp file
    std::string file_id;
    int existing_clip_count = 0;
    bool has_valid_metadata = false;
};

struct OpenShotProtectedAsset {
    std::string osp_path_str;
    std::string media_type;
    std::string source;        // "files" or "clips"
};

struct OpenShotValidationResult {
    bool file_loaded = false;
    bool is_valid = false;
    std::string error_message;

    std::filesystem::path osp_path;
    int fps_num = 0;
    int fps_den = 1;
    double project_fps = 0.0;

    int total_files_in_osp = 0;
    int total_clips_in_osp = 0;

    bool primary_found = false;
    int matched_secondary_count = 0;
    int expected_secondary_count = 0;

    std::vector<OpenShotMatchedAsset> matched_assets;
    std::vector<OpenShotProtectedAsset> protected_assets;
    std::vector<std::string> missing_from_osp;
    std::vector<std::string> warnings;
};

struct OpenShotClipChange {
    std::string action;        // "MOVED" or "ADDED"
    std::string role;          // "primary" or "secondary"
    std::string filename;
    std::string clip_id;
    std::int64_t layer = 0;
    double old_position_sec = 0.0;
    double new_position_sec = 0.0;
    double old_start_sec = 0.0;
    double new_start_sec = 0.0;
    double target_offset_ms = 0.0;
};

struct OpenShotSyncSummary {
    bool ok = false;
    std::string error_message;
    std::filesystem::path osp_path;
    std::filesystem::path backup_path;

    int clips_moved = 0;
    int clips_added = 0;
    int layers_added = 0;
    int protected_clips_untouched = 0;
    std::vector<OpenShotClipChange> changes;
};

class OpenShotProject {
public:
    // Lists all *.osp files directly inside openshot_dir, sorted alphabetically.
    static std::vector<std::filesystem::path> list_projects(
        const std::filesystem::path& openshot_dir);

    // Parses and validates an .osp file against the analyzed SyncReport.
    // Does NOT modify the file on disk.
    bool load_and_validate(const std::filesystem::path& osp_path,
                           const SyncReport& report,
                           OpenShotValidationResult& out_validation);

    // Applies synchronization to the loaded project and writes it back safely.
    // Protected assets (PNG, JPG, WEBP, external videos outside inputsvideos/) are untouched.
    OpenShotSyncSummary apply_sync_and_save(const SyncReport& report,
                                            const OpenShotSyncOptions& options);

private:
    std::filesystem::path osp_path_;
    JsonValue root_;
    double project_fps_ = 30.0;
    bool loaded_ = false;
    bool validated_ = false;
};

} // namespace vaa

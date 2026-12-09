/*
 * Declaracion de la integracion con OpenShot (.osp): busqueda de proyectos,
 * validacion de rutas de inputsvideos y sincronizacion segura del timeline.
 */

#pragma once

#include "json_value.hpp"
#include "types.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace vaa {

struct OpenShotSyncOptions {
    bool snap_to_fps = false;
    bool insert_unplaced_files = true;
    bool create_backup = true;
};

struct OpenShotMatchedAsset {
    std::string role;
    std::string filename;
    std::string osp_path_str;
    std::string file_id;
    int existing_clip_count = 0;
    bool has_valid_metadata = false;
};

struct OpenShotProtectedAsset {
    std::string osp_path_str;
    std::string media_type;
    std::string source;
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
    std::string action;
    std::string role;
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
    static std::vector<std::filesystem::path> list_projects(
        const std::filesystem::path& openshot_dir);

    bool load_and_validate(const std::filesystem::path& osp_path,
                           const SyncReport& report,
                           OpenShotValidationResult& out_validation);

    OpenShotSyncSummary apply_sync_and_save(const SyncReport& report,
                                            const OpenShotSyncOptions& options);

private:
    std::filesystem::path osp_path_;
    JsonValue root_;
    double project_fps_ = 30.0;
    bool loaded_ = false;
    bool validated_ = false;
};

}

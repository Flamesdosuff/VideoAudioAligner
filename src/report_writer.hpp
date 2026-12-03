#pragma once

#include "types.hpp"

#include <filesystem>
#include <string>

namespace vaa {

class ReportWriter {
public:
    static bool write_json(const SyncReport& report,
                           const std::filesystem::path& output_path,
                           std::string& error_out);

    static bool write_csv(const SyncReport& report,
                          const std::filesystem::path& output_path,
                          std::string& error_out);
};

} // namespace vaa

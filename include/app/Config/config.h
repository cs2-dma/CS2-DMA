#pragma once
#include <string>
#include <cstddef>
#include <vector>

namespace config {
    struct AsyncSaveStatus {
        std::size_t queued = 0;
        std::size_t failed = 0;
        bool writing = false;
    };

    AsyncSaveStatus GetAsyncSaveStatus();
    void Save();
    void SaveAsync();
    void SaveIfDirty(bool checkNow = false);
    bool FlushAsyncSaves();
    void Load();

    bool SaveNamed(const std::string& profileName);
    bool LoadNamed(const std::string& profileName);
    std::vector<std::string> ListProfiles();
    std::string GetActiveProfile();
}

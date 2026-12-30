#include "server/catalog_data.h"

#include <algorithm>
#include <filesystem>

#include "common/paths.h"

namespace cerdr {

bool Mod::canProvide(const std::string& function) const {
    return std::ranges::find(provides, function) != provides.end();
}

const Mod* CatalogData::mod(const std::string& id) const {
    const auto it = std::ranges::find(mods, id, &Mod::id);
    return it != mods.end() ? &*it : nullptr;
}

const Mod* CatalogData::styled(const std::string& id) const {
    return id == kControls ? &controls : mod(id);
}

std::string CatalogData::besideLayout(const std::string& path) const {
    return (std::filesystem::path(layoutFile).parent_path() / expandHome(path)).string();
}

}  // namespace cerdr

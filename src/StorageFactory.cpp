// =============================================================================
//  StorageFactory.cpp
// =============================================================================
#include "storage/StorageFactory.hpp"

#include "storage/HashStorage.hpp"
#include "storage/HybridStorage.hpp"
#include "storage/TreeStorage.hpp"

#include <cctype>
#include <stdexcept>
#include <string>

namespace storage {

std::unique_ptr<IStorage> StorageFactory::create(StorageKind kind, const StorageOptions& opt) {
    std::pmr::memory_resource* res =
        opt.resource ? opt.resource : std::pmr::get_default_resource();

    // std::make_unique : allocation et construction en une seule expression,
    // sans new visible. Si le constructeur lève, la mémoire est libérée
    // automatiquement (RAII, M01).
    switch (kind) {
        case StorageKind::Tree:   return std::make_unique<TreeStorage>(res);
        case StorageKind::Hash:   return std::make_unique<HashStorage>(res, opt.expectedSize);
        case StorageKind::Hybrid: return std::make_unique<HybridStorage>(res, opt.expectedSize);
    }
    throw std::invalid_argument("StorageFactory::create : strategie inconnue");
}

std::optional<StorageKind> StorageFactory::parse(std::string_view text) noexcept {
    std::string low;
    try {
        low.reserve(text.size());
        for (char c : text) low.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    } catch (...) {
        return std::nullopt;   // bad_alloc : on reste noexcept
    }
    if (low == "tree" || low == "map")             return StorageKind::Tree;
    if (low == "hash" || low == "unordered_map")   return StorageKind::Hash;
    if (low == "hybrid")                           return StorageKind::Hybrid;
    return std::nullopt;
}

} // namespace storage

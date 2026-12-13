// =============================================================================
//  StorageFactory.cpp
// =============================================================================
#include "storage/StorageFactory.hpp"

#include "storage/HashStorage.hpp"
#include "storage/HybridStorage.hpp"
#include "storage/InstrumentedStorage.hpp"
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
    std::unique_ptr<IStorage> base;
    switch (kind) {
        case StorageKind::Tree:   base = std::make_unique<TreeStorage>(res); break;
        case StorageKind::Hash:   base = std::make_unique<HashStorage>(res, opt.expectedSize); break;
        case StorageKind::Hybrid: base = std::make_unique<HybridStorage>(res, opt.expectedSize); break;
    }
    if (!base) throw std::invalid_argument("StorageFactory::create : strategie inconnue");

    // Decorator optionnel. La propriété est TRANSFÉRÉE au Decorator : si sa
    // construction lève, `base` a déjà été déplacé dans le paramètre, et le
    // unique_ptr de ce paramètre libère la stratégie. Il n'y a pas de fuite.
    if (opt.instrumented) return std::make_unique<InstrumentedStorage>(std::move(base));
    return base;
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

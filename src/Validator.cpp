// =============================================================================
//  Validator.cpp — Implémentation des règles de validation
// =============================================================================
#include "storage/Validator.hpp"

#include "storage/Errors.hpp"

#include <array>
#include <cmath>
#include <string_view>

namespace storage {

namespace {

constexpr std::array<std::string_view, 4> kKnownTypes{"speed", "flow", "occupancy", "mixed"};

/// Vérifie qu'un double est fini et dans [lo, hi]. Une comparaison seule ne
/// suffit pas : NaN rend toutes les comparaisons fausses, il passerait donc
/// un test du type « !(x < lo) && !(x > hi) ». On teste std::isfinite d'abord.
bool inRange(double x, double lo, double hi) noexcept {
    return std::isfinite(x) && x >= lo && x <= hi;
}

void checkText(std::vector<std::string>& out, const char* field, const std::string& v) {
    if (v.empty())
        out.emplace_back(std::string(field) + " vide");
    else if (v.size() > Validator::kMaxTextLength)
        out.emplace_back(std::string(field) + " trop long (> 64 caracteres)");
}

} // namespace

bool Validator::isKnownType(const std::string& t) noexcept {
    for (auto k : kKnownTypes)
        if (k == t) return true;
    return false;
}

std::vector<std::string> Validator::problems(const Sensor& s) {
    std::vector<std::string> out;
    if (s.id <= 0) out.emplace_back("id doit etre > 0");
    checkText(out, "name", s.name);
    checkText(out, "location", s.location);
    if (!isKnownType(s.type))
        out.emplace_back("type inconnu '" + s.type + "' (speed|flow|occupancy|mixed)");
    if (!inRange(s.speed, 0.0, kMaxSpeed))         out.emplace_back("speed hors [0, 300]");
    if (!inRange(s.flow, 0.0, kMaxFlow))           out.emplace_back("flow hors [0, 10000]");
    if (!inRange(s.occupancy, 0.0, kMaxOccupancy)) out.emplace_back("occupancy hors [0, 100]");
    if (!std::isfinite(s.value))                   out.emplace_back("value non finie");
    if (s.timestamp < 0)                           out.emplace_back("timestamp negatif");
    return out;
}

bool Validator::isValid(const Sensor& s) {
    return problems(s).empty();
}

void Validator::check(const Sensor& s) {
    const auto errs = problems(s);
    if (errs.empty()) return;
    std::string msg = "capteur invalide (id=" + std::to_string(s.id) + ") : ";
    for (std::size_t i = 0; i < errs.size(); ++i) {
        if (i) msg += "; ";
        msg += errs[i];
    }
    throw InvalidSensorError(msg);
}

} // namespace storage

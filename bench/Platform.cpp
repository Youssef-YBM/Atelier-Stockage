// =============================================================================
//  Platform.cpp — Implémentation Windows (et repli minimal pour Linux)
// =============================================================================
#include "Platform.hpp"

#include <algorithm>
#include <cstring>
#include <sstream>
#include <thread>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00   // Windows 10+ : GetSystemCpuSetInformation
#endif
#include <windows.h>
#include <powrprof.h>
#include <psapi.h>
#else
#include <sched.h>
#include <sys/utsname.h>
#include <fstream>
#endif

#if defined(_MSC_VER)
#include <intrin.h>
#elif defined(__GNUC__) && (defined(__x86_64__) || defined(__i386__))
#include <cpuid.h>
#endif

namespace bench {

namespace {

/// Nom commercial du CPU, lu par l'instruction CPUID (feuilles 0x80000002–4).
std::string cpuBrand() {
    unsigned int regs[12] = {};
#if defined(_MSC_VER)
    int r[4];
    __cpuid(r, 0x80000000);
    if (static_cast<unsigned>(r[0]) < 0x80000004u) return "inconnu";
    for (unsigned i = 0; i < 3; ++i) {
        __cpuid(r, static_cast<int>(0x80000002u + i));
        std::memcpy(&regs[i * 4], r, sizeof r);
    }
#elif defined(__GNUC__) && (defined(__x86_64__) || defined(__i386__))
    if (__get_cpuid_max(0x80000000u, nullptr) < 0x80000004u) return "inconnu";
    for (unsigned i = 0; i < 3; ++i)
        __get_cpuid(0x80000002u + i, &regs[i * 4], &regs[i * 4 + 1], &regs[i * 4 + 2], &regs[i * 4 + 3]);
#else
    return "inconnu";
#endif
    std::string s(reinterpret_cast<const char*>(regs), sizeof regs);
    s = s.c_str();                                   // coupe au premier '\0'
    const auto b = s.find_first_not_of(' ');
    return b == std::string::npos ? s : s.substr(b);
}

[[maybe_unused]] std::string gib(unsigned long long bytes) {   // utilisée seulement sous Windows
    std::ostringstream os;
    os.setf(std::ios::fixed);
    os.precision(1);
    os << static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0) << " Gio";
    return os.str();
}

#if defined(_WIN32)

std::string regString(HKEY root, const char* path, const char* name) {
    char  buf[256] = {};
    DWORD size     = sizeof buf;
    if (RegGetValueA(root, path, name, RRF_RT_REG_SZ, nullptr, buf, &size) != ERROR_SUCCESS)
        return "inconnu";
    return buf;
}

std::string wideToUtf8(const wchar_t* w) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return {};
    std::string s(static_cast<std::size_t>(n - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr);
    return s;
}

/// Version réelle de Windows. GetVersionEx ment depuis Windows 8.1 (il faut un
/// manifeste), donc on appelle RtlGetVersion dans ntdll.
std::string windowsVersion() {
    using Fn = LONG(WINAPI*)(PRTL_OSVERSIONINFOW);
    RTL_OSVERSIONINFOW vi{};
    vi.dwOSVersionInfoSize = sizeof vi;
    if (HMODULE ntdll = GetModuleHandleW(L"ntdll.dll"))
        if (auto proc = GetProcAddress(ntdll, "RtlGetVersion"))
            reinterpret_cast<Fn>(reinterpret_cast<void*>(proc))(&vi);
    const char* key = "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
    std::ostringstream os;
    // Note : la clé ProductName affiche encore « Windows 10 » sur Windows 11.
    // C'est le numéro de build >= 22000 qui identifie Windows 11.
    os << (vi.dwBuildNumber >= 22000 ? "Windows 11" : "Windows 10") << " ("
       << regString(HKEY_LOCAL_MACHINE, key, "EditionID") << ", "
       << regString(HKEY_LOCAL_MACHINE, key, "DisplayVersion") << ") build "
       << vi.dwMajorVersion << '.' << vi.dwMinorVersion << '.' << vi.dwBuildNumber;
    return os.str();
}

/// Ensembles de CPU : pour chaque processeur logique, sa « classe
/// d'efficacité ». Sur Alder Lake : 1 = P-core (performance), 0 = E-core.
struct CpuSetEntry { unsigned logical; unsigned core; unsigned effClass; };

std::vector<CpuSetEntry> cpuSets() {
    std::vector<CpuSetEntry> out;
    ULONG len = 0;
    GetSystemCpuSetInformation(nullptr, 0, &len, GetCurrentProcess(), 0);
    if (len == 0) return out;
    std::vector<unsigned char> buf(len);
    auto* base = reinterpret_cast<PSYSTEM_CPU_SET_INFORMATION>(buf.data());
    if (!GetSystemCpuSetInformation(base, len, &len, GetCurrentProcess(), 0)) return out;
    for (ULONG off = 0; off < len;) {
        auto* e = reinterpret_cast<PSYSTEM_CPU_SET_INFORMATION>(buf.data() + off);
        if (e->Type == CpuSetInformation)
            out.push_back({e->CpuSet.LogicalProcessorIndex, e->CpuSet.CoreIndex,
                           e->CpuSet.EfficiencyClass});
        off += e->Size;
    }
    return out;
}

std::string powerScheme() {
    GUID* guid = nullptr;
    if (PowerGetActiveScheme(nullptr, &guid) != ERROR_SUCCESS || !guid) return "inconnu";
    wchar_t name[256] = {};
    DWORD   size      = sizeof name;
    std::string res   = "inconnu";
    if (PowerReadFriendlyName(nullptr, guid, nullptr, nullptr,
                              reinterpret_cast<UCHAR*>(name), &size) == ERROR_SUCCESS)
        res = wideToUtf8(name);
    LocalFree(guid);   // alloué par PowerGetActiveScheme
    return res;
}

#endif // _WIN32

} // namespace

// -----------------------------------------------------------------------------
MachineInfo collectMachineInfo() {
    MachineInfo m;
#if defined(_WIN32)
    const char* bios = "HARDWARE\\DESCRIPTION\\System\\BIOS";
    m.add("machine", regString(HKEY_LOCAL_MACHINE, bios, "SystemManufacturer") + " " +
                     regString(HKEY_LOCAL_MACHINE, bios, "SystemProductName"));
    m.add("bios", regString(HKEY_LOCAL_MACHINE, bios, "BIOSVersion"));
    m.add("cpu", cpuBrand());

    const auto sets = cpuSets();
    unsigned pLogical = 0, eLogical = 0, maxClass = 0;
    for (const auto& s : sets) maxClass = std::max(maxClass, s.effClass);
    std::vector<unsigned> pCores, eCores;
    for (const auto& s : sets) {
        auto& cores = (s.effClass == maxClass) ? pCores : eCores;
        ((s.effClass == maxClass) ? pLogical : eLogical)++;
        if (std::find(cores.begin(), cores.end(), s.core) == cores.end()) cores.push_back(s.core);
    }
    std::ostringstream topo;
    topo << sets.size() << " processeurs logiques ; " << pCores.size() << " coeurs P ("
         << pLogical << " logiques), " << eCores.size() << " coeurs E (" << eLogical << " logiques)";
    m.add("topologie", topo.str());

    MEMORYSTATUSEX ms{};
    ms.dwLength = sizeof ms;
    GlobalMemoryStatusEx(&ms);
    m.add("ram_totale", gib(ms.ullTotalPhys));
    m.add("ram_disponible_au_lancement", gib(ms.ullAvailPhys));

    m.add("os", windowsVersion());
    SYSTEM_POWER_STATUS ps{};
    GetSystemPowerStatus(&ps);
    m.add("alimentation", ps.ACLineStatus == 1 ? "secteur" : (ps.ACLineStatus == 0 ? "BATTERIE" : "inconnue"));
    if (ps.BatteryLifePercent != 255) m.add("batterie", std::to_string(ps.BatteryLifePercent) + " %");
    m.add("plan_alimentation", powerScheme());
#else
    m.add("cpu", cpuBrand());
    m.add("threads_materiels", std::to_string(std::thread::hardware_concurrency()));
    utsname u{};
    if (uname(&u) == 0) m.add("os", std::string(u.sysname) + " " + u.release);
#endif
    return m;
}

std::string pinToPerformanceCore(bool enable) {
    if (!enable) return "desactive (--no-pin)";
#if defined(_WIN32)
    // Premier processeur logique de la classe d'efficacité la plus haute :
    // on ne suppose pas que le processeur logique 0 est un P-core, on le vérifie.
    const auto sets = cpuSets();
    unsigned target = 0, best = 0;
    bool found = false;
    for (const auto& s : sets)
        if (!found || s.effClass > best) { best = s.effClass; target = s.logical; found = true; }
    const DWORD_PTR mask = DWORD_PTR{1} << target;
    const bool okAff  = SetThreadAffinityMask(GetCurrentThread(), mask) != 0;
    const bool okPrio = SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS) != 0;
    const bool okThr  = SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST) != 0;
    std::ostringstream os;
    os << "thread epingle sur le processeur logique " << target << " (classe d'efficacite "
       << best << (sets.empty() ? ", topologie inconnue" : ", la plus performante") << ") : "
       << (okAff ? "ok" : "ECHEC") << " ; priorite HIGH_PRIORITY_CLASS : " << (okPrio ? "ok" : "ECHEC")
       << " ; thread THREAD_PRIORITY_HIGHEST : " << (okThr ? "ok" : "ECHEC");
    return os.str();
#else
    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET(0, &set);
    const bool ok = sched_setaffinity(0, sizeof set, &set) == 0;
    return std::string("thread epingle sur le CPU 0 : ") + (ok ? "ok" : "ECHEC");
#endif
}

std::size_t processPrivateBytes() {
#if defined(_WIN32)
    PROCESS_MEMORY_COUNTERS_EX pmc{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof pmc))
        return pmc.PrivateUsage;
#endif
    return 0;
}

std::size_t processPeakWorkingSet() {
#if defined(_WIN32)
    PROCESS_MEMORY_COUNTERS pmc{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof pmc)) return pmc.PeakWorkingSetSize;
#endif
    return 0;
}

bool onAcPower() {
#if defined(_WIN32)
    SYSTEM_POWER_STATUS ps{};
    if (GetSystemPowerStatus(&ps)) return ps.ACLineStatus != 0;
#endif
    return true;
}

} // namespace bench

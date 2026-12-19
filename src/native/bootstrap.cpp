#include "native/bootstrap.hpp"
#include "native/host_protocol.hpp"
#include "app/editor_application.hpp"
#include "app/event_log.hpp"
#include "native/native_relic_equip.hpp"
#include "app/process_guard.hpp"
#include "data/game_assets.hpp"
#include "data/overlay_config.hpp"
#include "game/pattern.hpp"
#include <algorithm>
#include <charconv>
#include <sstream>

namespace ern {
namespace {
std::atomic<bool> fixture_attached = false;
std::filesystem::path module_path(HMODULE module) {
    std::wstring path(32768, L'\0');
    const auto size = GetModuleFileNameW(module, path.data(), static_cast<DWORD>(path.size()));
    path.resize(size);
    return path;
}

std::string file_version(const std::filesystem::path &path) {
    DWORD ignored = 0;
    const auto size = GetFileVersionInfoSizeW(path.c_str(), &ignored);
    std::vector<std::byte> data(size);
    if (size == 0 || !GetFileVersionInfoW(path.c_str(), 0, size, data.data()))
        return "Unknown";
    VS_FIXEDFILEINFO *info = nullptr;
    UINT info_size = 0;
    if (!VerQueryValueW(data.data(), L"\\", reinterpret_cast<void **>(&info), &info_size) ||
        info_size < sizeof(*info))
        return "Unknown";
    return std::to_string(HIWORD(info->dwFileVersionMS)) + "." +
           std::to_string(LOWORD(info->dwFileVersionMS)) + "." +
           std::to_string(HIWORD(info->dwFileVersionLS)) + "." +
           std::to_string(LOWORD(info->dwFileVersionLS));
}

std::string ini_string(const wchar_t *section, const wchar_t *key,
                       const std::filesystem::path &path) {
    wchar_t buffer[64]{};
    GetPrivateProfileStringW(section, key, L"", buffer, 64, path.c_str());
    std::string text;
    for (const auto ch : std::wstring_view(buffer))
        text.push_back(ch > 127 ? '?' : static_cast<char>(ch));
    return text;
}

std::optional<std::uint32_t> ini_number(const wchar_t *section, const wchar_t *key,
                                        const std::filesystem::path &path) {
    const auto text = ini_string(section, key, path);
    auto view = std::string_view(text);
    const int base = view.starts_with("0x") || view.starts_with("0X") ? 16 : 10;
    if (base == 16)
        view.remove_prefix(2);
    std::uint32_t value = 0;
    const auto result = std::from_chars(view.data(), view.data() + view.size(), value, base);
    if (view.empty() || result.ec != std::errc{} || result.ptr != view.data() + view.size())
        return std::nullopt;
    return value;
}

DlcState installed_dlc() {
    const auto steam = GetModuleHandleW(L"steam_api64.dll");
    if (!steam)
        return DlcState::Unknown;
    const auto apps =
        reinterpret_cast<void *(*)()>(GetProcAddress(steam, "SteamAPI_SteamApps_v008"));
    const auto installed = reinterpret_cast<bool (*)(void *, std::uint32_t)>(
        GetProcAddress(steam, "SteamAPI_ISteamApps_BIsDlcInstalled"));
    if (!apps || !installed)
        return DlcState::Unknown;
    auto *api = apps();
    if (!api)
        return DlcState::Unknown;
    // The Forsaken Hollows. Read the already initialized Steam interface only.
    return installed(api, game_layout::forsaken_hollows_app) ? DlcState::Present : DlcState::Absent;
}
bool read_live_memory(Address address, std::span<std::byte> destination) {
    if (address < 0x10000 || destination.empty() || address > UINTPTR_MAX - destination.size())
        return false;
    SIZE_T copied = 0;
    return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void *>(address),
                             destination.data(), destination.size(), &copied) &&
           copied == destination.size();
}

bool read_section_memory(Address section_address, std::span<std::byte> destination) {
    if (section_address < 0x10000 || destination.empty() ||
        section_address > UINTPTR_MAX - destination.size())
        return false;
    SYSTEM_INFO system_info{};
    GetSystemInfo(&system_info);
    const std::size_t page_size = system_info.dwPageSize ? system_info.dwPageSize : 4096;
    bool read_any = false;
    std::size_t offset = 0;
    while (offset < destination.size()) {
        MEMORY_BASIC_INFORMATION mbi{};
        const auto current = section_address + offset;
        if (VirtualQuery(reinterpret_cast<const void *>(current), &mbi, sizeof(mbi)) == 0 ||
            mbi.RegionSize == 0)
            break;
        const auto region_end =
            reinterpret_cast<Address>(mbi.BaseAddress) + static_cast<Address>(mbi.RegionSize);
        if (region_end <= current)
            break;
        const auto chunk_size =
            std::min<std::size_t>(destination.size() - offset, region_end - current);
        const bool readable =
            mbi.State == MEM_COMMIT && (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) == 0;
        if (readable) {
            if (read_live_memory(current, destination.subspan(offset, chunk_size))) {
                read_any = true;
            } else if (chunk_size > page_size) {
                for (std::size_t page_offset = 0; page_offset < chunk_size;
                     page_offset += page_size) {
                    const auto slice = std::min(page_size, chunk_size - page_offset);
                    if (read_live_memory(current + page_offset,
                                         destination.subspan(offset + page_offset, slice)))
                        read_any = true;
                }
            }
        }
        offset += chunk_size;
    }
    return read_any;
}

bool write_live_memory(Address address, std::span<const std::byte> bytes) {
    SIZE_T copied = 0;
    return WriteProcessMemory(GetCurrentProcess(), reinterpret_cast<void *>(address), bytes.data(),
                              bytes.size(), &copied) &&
           copied == bytes.size();
}

std::variant<RelicRoots, std::string> locate_game_roots() {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    IMAGE_DOS_HEADER dos{};
    if (!read_live_memory(base, std::as_writable_bytes(std::span(&dos, 1))) ||
        dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew <= 0)
        return std::string{"Cannot inspect the executable for relic signatures."};
    IMAGE_NT_HEADERS64 nt{};
    if (!read_live_memory(base + dos.e_lfanew, std::as_writable_bytes(std::span(&nt, 1))) ||
        nt.Signature != IMAGE_NT_SIGNATURE || nt.FileHeader.NumberOfSections > 96)
        return std::string{"Cannot inspect the executable for relic signatures."};
    const auto section_table = base + dos.e_lfanew + sizeof(DWORD) + sizeof(IMAGE_FILE_HEADER) +
                               nt.FileHeader.SizeOfOptionalHeader;
    for (unsigned int i = 0; i < nt.FileHeader.NumberOfSections; ++i) {
        IMAGE_SECTION_HEADER section{};
        if (!read_live_memory(section_table + i * sizeof(section),
                              std::as_writable_bytes(std::span(&section, 1))))
            return std::string{"Cannot inspect the executable for relic signatures."};
        if (std::string_view(reinterpret_cast<char *>(section.Name), 5) != ".text")
            continue;
        if (section.Misc.VirtualSize == 0 ||
            section.Misc.VirtualSize > nt.OptionalHeader.SizeOfImage ||
            section.VirtualAddress > nt.OptionalHeader.SizeOfImage - section.Misc.VirtualSize)
            return std::string{"Cannot inspect the executable for relic signatures."};
        std::vector<std::byte> code(section.Misc.VirtualSize);
        const auto section_address = base + section.VirtualAddress;
        if (!read_section_memory(section_address, code))
            return std::string{"Cannot inspect the executable for relic signatures."};
        const auto item_pattern = parse_pattern(game_layout::item_signature);
        const auto game_pattern = parse_pattern(game_layout::game_signature);
        const auto world_pattern = parse_pattern(game_layout::world_signature);
        const auto item_global = find_unique_rip_target(code, section_address, *item_pattern,
                                                        game_layout::item_displacement);
        const auto game_global = find_unique_rip_target(code, section_address, *game_pattern,
                                                        game_layout::game_displacement);
        auto world_global = find_unique_rip_target(code, section_address, *world_pattern,
                                                   game_layout::world_displacement);
        if (!item_global || !game_global) {
            return std::string{
                "Relic signatures are missing or ambiguous. This game build is not supported yet."};
        }
        if (*item_global < base || *game_global < base ||
            *item_global - base > nt.OptionalHeader.SizeOfImage - sizeof(Address) ||
            *game_global - base > nt.OptionalHeader.SizeOfImage - sizeof(Address))
            return std::string{"Cannot inspect the executable for relic signatures."};
        if (world_global &&
            (*world_global < base ||
             *world_global - base > nt.OptionalHeader.SizeOfImage - sizeof(Address)))
            world_global.reset();
        const auto roots = RelicRoots{*item_global, *game_global, world_global.value_or(0)};
        if (!world_global)
            application().log(
                "WorldChrMan signature unavailable. Roundtable-only editing is locked.");
        std::ostringstream message;
        message << "Relic signatures found. Globals at 0x" << std::hex << *item_global - base
                << " and 0x" << *game_global - base;
        application().log(message.str());
        return roots;
    }
    return std::string{"Cannot inspect the executable for relic signatures."};
}

bool startup_failure(const std::filesystem::path &directory, const char *message) {
    EventLog log;
    log.set_path(directory / "ern-relics.log");
    log.enqueue(std::string("ERN Relics " ERN_VERSION ": ") + message);
    log.flush();
    return false;
}
} // namespace

bool test_host_attached() { return fixture_attached.load(); }

bool bootstrap_application(HMODULE module) {
    RuntimeEnvironment environment;
    environment.directory = module_path(module).parent_path();
    const auto executable = module_path(nullptr);
    const bool host = _wcsicmp(executable.filename().c_str(), L"ern-relics-host.exe") == 0;
    if (!host && _wcsicmp(executable.filename().c_str(), L"nightreign.exe") != 0)
        return startup_failure(environment.directory,
                               "Unsupported executable. Initialization stopped.");
    if (!host && eac_running_or_unavailable())
        return startup_failure(
            environment.directory,
            "EAC is running, or process enumeration failed. Initialization stopped.");
    const auto ini = environment.directory / "ern-relics.ini";
    std::vector<std::string> config_warnings;
    if (const auto raw = ini_string(L"overlay", L"hotkey", ini); !raw.empty()) {
        if (const auto key = parse_hotkey(raw))
            environment.hotkey = *key;
        else if (const auto code = ini_number(L"overlay", L"hotkey", ini);
                 code && *code >= VK_F1 && *code <= VK_F24)
            environment.hotkey = static_cast<int>(*code);
        else
            config_warnings.push_back("Invalid overlay.hotkey '" + raw +
                                      "' in ern-relics.ini; expected F1-F24. Using F8.");
    }
    if (const auto raw = ini_string(L"overlay", L"open_on_start", ini); !raw.empty()) {
        if (const auto value = parse_ini_bool(raw))
            environment.open_on_start = host || *value;
        else {
            environment.open_on_start = host;
            config_warnings.push_back("Invalid overlay.open_on_start '" + raw +
                                      "' in ern-relics.ini; expected true or false. Using false.");
        }
    } else
        environment.open_on_start = host;
    if (const auto raw = ini_string(L"overlay", L"fmg_colors", ini); !raw.empty()) {
        if (const auto value = parse_ini_bool(raw))
            environment.fmg_colors = *value;
        else
            config_warnings.push_back("Invalid overlay.fmg_colors '" + raw +
                                      "' in ern-relics.ini; expected true or false. Using true.");
    }
    if (const auto offset = ini_number(L"reader", L"equipped_offset", ini);
        offset && *offset >= 0x100 && *offset <= 0x2000 && *offset % 4 == 0)
        environment.equipped_offset = *offset;
    environment.executable_version = host ? "DX12 test host" : file_version(executable);
    environment.layout_verified =
        (host || environment.executable_version == game_layout::executable_version) &&
        environment.equipped_offset == game_layout::equipped_relics;
    environment.read = read_live_memory;
    environment.write = write_live_memory;
    if (host) {
        const auto get_fixture = reinterpret_cast<const HostFixture *(*)()>(
            GetProcAddress(GetModuleHandleW(nullptr), "ern_host_fixture"));
        const auto *fixture = get_fixture ? get_fixture() : nullptr;
        if (!fixture || fixture->magic != fixture_magic || !fixture->rules || !fixture->read ||
            !fixture->write)
            return startup_failure(environment.directory,
                                   "The test host did not provide synthetic rules.");
        environment.rules = *fixture->rules;
        environment.read = fixture->read;
        environment.write = fixture->write;
        if (fixture->assets)
            environment.assets = *fixture->assets;
        environment.locate_roots = [roots = fixture->roots] {
            return std::variant<RelicRoots, std::string>{roots};
        };
        environment.dlc = [] { return DlcState::Unknown; };
        environment.journal_name = "fixture-edits.jsonl";
        environment.source_label = "Synthetic test rules";
        wchar_t game[32768]{}, regulation[32768]{};
        const auto game_size =
            GetEnvironmentVariableW(L"ERN_RELICS_TEST_GAME_DIRECTORY", game, 32768);
        if (game_size > 0 && game_size < 32768)
            environment.game_directory = game;
        const auto rule_size =
            GetEnvironmentVariableW(L"ERN_RELICS_TEST_REGULATION", regulation, 32768);
        if (rule_size > 0 && rule_size < 32768) {
            environment.rules = FileRuleSource{regulation};
            environment.source_label = "Active regulation.bin";
        }
    } else {
        environment.game_directory = executable.parent_path();
        environment.rules = FileRuleSource{environment.game_directory / "regulation.bin"};
        environment.locate_roots = locate_game_roots;
        environment.dlc = installed_dlc;
        if (environment.layout_verified) {
            if (const auto error = install_native_relic_equip(environment.read, environment.write))
                environment.edit_lock = *error;
            environment.commit = commit_native_relic_edit;
            environment.native_edit_error = native_relic_equip_error;
        }
    }
    if (!environment.game_directory.empty())
        environment.load_assets = [directory = environment.game_directory](auto icons) {
            return read_game_assets(directory, icons);
        };
    const bool native_refresh = !host && environment.layout_verified;
    const auto refresh_error = environment.edit_lock;
    application().initialize(std::move(environment));
    for (const auto &warning : config_warnings)
        application().log(warning);
    if (native_refresh)
        application().log(
            refresh_error.empty()
                ? "Native relic equipment callback installed through PlayerIns dispatch; game code unchanged."
                : refresh_error);
    fixture_attached.store(host);
    return true;
}
} // namespace ern

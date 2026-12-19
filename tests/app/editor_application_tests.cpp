#include "app/editor_application.hpp"
#include "support/check.hpp"
#include "support/memory_fixture.hpp"
#include "support/regulation_fixture.hpp"
#include "support/synthetic_rules.hpp"
#include <algorithm>
#include <fstream>
#include <future>

namespace {
using namespace std::chrono_literals;
using View = std::shared_ptr<const ern::EditorView>;

struct Fixture {
    const std::filesystem::path directory =
        std::filesystem::temp_directory_path() /
        ("application-test-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::mutex memory_mutex;
    test::Fixture memory;
    std::atomic<unsigned int> writes = 0;
    std::atomic<bool> caller_access = false;
    const std::thread::id caller = std::this_thread::get_id();

    Fixture() { std::filesystem::create_directories(directory); }
    ~Fixture() {
        std::error_code ignored;
        for (const auto *name :
             {L"presets/demo.json", L"presets/\u6d4b\u8bd5.txt", L"presets/\u6d4b\u8bd5.json",
              L"presets", L"regulation.bin", L"relic-edits.jsonl", L"ern-relics.log"})
            std::filesystem::remove(directory / name, ignored);
        std::filesystem::remove(directory, ignored);
    }
    ern::RuntimeEnvironment environment() {
        ern::RuntimeEnvironment value;
        value.directory = directory;
        value.layout_verified = true;
        value.rules = synthetic_rules();
        value.assets.item_names[102] = "Fixture relic";
        value.read = [this](auto address, auto output) {
            if (std::this_thread::get_id() == caller)
                caller_access = true;
            std::lock_guard lock(memory_mutex);
            return memory.read(address, output);
        };
        value.write = [this](ern::Address address, std::span<const std::byte> input) {
            if (std::this_thread::get_id() == caller)
                caller_access = true;
            test::require(journal_size() > 0, "Memory changed before its journal was flushed");
            std::lock_guard lock(memory_mutex);
            ++writes;
            std::memcpy(memory.bytes.data() + address - test::Fixture::base, input.data(),
                        input.size());
            return true;
        };
        value.locate_roots = [this] {
            return std::variant<ern::RelicRoots, std::string>{memory.roots};
        };
        value.dlc = [] { return ern::DlcState::Unknown; };
        return value;
    }
    std::uintmax_t journal_size() const {
        std::error_code error;
        const auto size = std::filesystem::file_size(directory / "relic-edits.jsonl", error);
        return error ? 0 : size;
    }
    auto bytes() {
        std::lock_guard lock(memory_mutex);
        return memory.bytes;
    }
    template <typename T> void put(ern::Address address, const T &value) {
        std::lock_guard lock(memory_mutex);
        memory.put(address, value);
    }
};

template <typename Ready> View await(ern::EditorApplication &app, Ready ready) {
    const auto deadline = std::chrono::steady_clock::now() + 5s;
    do {
        if (auto view = app.view(); view && ready(*view))
            return view;
        std::this_thread::sleep_for(1ms);
    } while (std::chrono::steady_clock::now() < deadline);
    throw std::runtime_error("The application worker did not publish the expected result");
}
View idle(ern::EditorApplication &app) {
    return await(app, [&](const auto &) { return !app.commands_blocked(); });
}
View request(ern::EditorApplication &app, ern::EditorAction action, View observed = {}) {
    const auto current = idle(app);
    const auto operation = app.submit(*(observed ? observed : current), std::move(action));
    test::require(operation.has_value(), "An idle application refused a command");
    return await(app, [&](const auto &view) {
        return !app.commands_blocked() && view.completion &&
               view.completion->operation == *operation;
    });
}
const ern::EditorOutcome &outcome(const View &view) { return view->completion->outcome; }
void require_stale(const View &view) {
    const auto *rejected = std::get_if<ern::EditRejected>(&outcome(view));
    test::require(rejected && rejected->reason == ern::EditRejectReason::Stale,
                  "An outdated review retained authority to change the editor");
}
void require_applied(const View &view, std::size_t count = 1) {
    const auto *applied = std::get_if<ern::AppliedDrafts>(&outcome(view));
    test::require(applied && !applied->result.failure && applied->result.applied == count,
                  "A valid application command applied the wrong number of relics");
}

void unsupported_preset_filenames() {
    Fixture fixture;
    const auto directory = fixture.directory / "presets";
    std::filesystem::create_directory(directory);
    const ern::Preset preset{};
    for (const auto *name : {L"demo.json", L"\u6d4b\u8bd5.txt", L"\u6d4b\u8bd5.json"}) {
        std::ofstream file(directory / name);
        file << ern::serialize_preset(preset);
        test::require(bool(file), "Could not write a startup preset filename fixture");
    }
    ern::EditorApplication app;
    app.initialize(fixture.environment());
    app.start();
    const auto initial = await(
        app, [&](const auto &view) { return !app.commands_blocked() || view.worker_stopped(); });
    test::require(initial->application_error.empty() && initial->editing_supported() &&
                      !initial->preset_error && initial->presets->size() == 1 &&
                      initial->presets->front().name == "demo" &&
                      initial->presets->front().contents == preset,
                  "Unsupported Unicode filenames stopped startup or hid a valid preset");
    const auto reloaded = request(app, ern::ReloadPresets{});
    test::require(!reloaded->preset_error && reloaded->presets->size() == 1 &&
                      request(app, ern::SetEffect{0, {0, ern::EffectField::Effect}, 7000400})
                              ->review.relic_count == 1,
                  "The worker stopped handling commands after scanning Unicode filenames");
}

void workflows() {
    Fixture fixture;
    View retained;
    {
        ern::EditorApplication app;
        app.initialize(fixture.environment());
        app.start();
        retained = idle(app);
        app.start(); // Repeated startup does not reinitialize a running worker.
        test::require(retained->editing_supported() && retained->review.relic_count == 0,
                      "The worker did not publish a usable initial view");
        const auto initial_memory = fixture.bytes();
        const auto saved = request(app, ern::SavePreset{"demo"});
        test::require(std::holds_alternative<ern::SavedPresetResult>(outcome(saved)) &&
                          saved->presets->size() == 1 && retained->presets->empty(),
                      "Saving failed or mutated an already published preset list");
        const auto preset = *saved->presets->front().contents;
        const auto duplicate = request(app, ern::SavePreset{"DEMO"});
        test::require(std::get<ern::PresetStoreError>(outcome(duplicate)) ==
                              ern::PresetStoreError::AlreadyExists &&
                          duplicate->presets->size() == 1 &&
                          duplicate->presets->front().contents == preset,
                      "An implicit save replaced an existing preset through a case alias");
        auto view = request(app, ern::SetEffect{0, {0, ern::EffectField::Effect}, 7000400});
        test::require(view->review.relic_count == 1 && retained->review.relic_count == 0 &&
                          retained->drafts[0]->effects.rows[0].effect == 7000401,
                      "Draft staging changed an older immutable view");
        const auto reviewed = view;
        view = request(app, ern::SetEffect{0, {1, ern::EffectField::Effect}, 7000601});
        for (const ern::EditorAction &action : std::array<ern::EditorAction, 5>{
                 ern::SetEffect{0, {0, ern::EffectField::Effect}, 7000401}, ern::ReloadSlot{0},
                 ern::DiscardDrafts{}, ern::ApplyDrafts{}, ern::LoadPreset{preset}})
            require_stale(request(app, action, reviewed));
        test::require(fixture.writes == 0 && fixture.journal_size() == 0,
                      "An obsolete draft review reached persistence");
        view = request(app, ern::SavePreset{"demo", ern::PresetSaveMode::Replace}, reviewed);
        test::require(std::holds_alternative<ern::SavedPresetResult>(outcome(view)) &&
                          view->presets->front().contents == preset,
                      "Newer drafts blocked saving or changed the saved equipped relics");
        view = request(app, ern::DiscardDrafts{});
        view = request(app, ern::SetEffect{0, {0, ern::EffectField::Effect}, 7000400});
        view = request(app, ern::SetEffect{1, {0, ern::EffectField::Effect}, 7000400});
        const auto edited = request(app, ern::ApplyDrafts{});
        require_applied(edited, 2);
        view = request(app, ern::SavePreset{"demo"});
        test::require(std::get<ern::PresetStoreError>(outcome(view)) ==
                              ern::PresetStoreError::AlreadyExists &&
                          view->presets->front().contents == preset,
                      "A rejected create changed an existing preset after editing");
        view = request(app, ern::SavePreset{"demo", ern::PresetSaveMode::Replace});
        test::require(std::holds_alternative<ern::SavedPresetResult>(outcome(view)) &&
                          view->presets->front().contents != preset &&
                          saved->presets->front().contents == preset,
                      "Explicit replacement failed or changed an already published preset list");
        view = request(app, ern::SetEffect{2, {0, ern::EffectField::Effect}, 7000400});
        test::require(view->drafts != edited->drafts, "The Undo fixture did not change its drafts");
        view = request(app, ern::UndoEdit{}, edited);
        const auto &undone = std::get<ern::UndoneEdit>(outcome(view)).result;
        test::require(!undone.failure && undone.restored == 2 && !view->can_undo &&
                          fixture.bytes() == initial_memory,
                      "Undo did not restore memory through the application boundary");
        view = request(app, ern::SetEffect{0, {0, ern::EffectField::Effect}, 7000400});
        view = request(app, ern::LoadPreset{preset});
        test::require(std::holds_alternative<ern::LoadedPresetResult>(outcome(view)) &&
                          view->review.relic_count == 0,
                      "Loading a preset failed to replace drafts without writing memory");
        view = request(app, ern::SavePreset{"../invalid"});
        test::require(std::get<ern::PresetStoreError>(outcome(view)) ==
                          ern::PresetStoreError::InvalidName,
                      "The application lost typed preset storage errors");
        request(app, ern::SetEffect{0, {0, ern::EffectField::Effect}, 7000400});
        const auto applied = request(app, ern::ApplyDrafts{});
        require_applied(applied);
        fixture.put(test::Fixture::base + 0x308, ern::Address{0});
        const auto unloaded =
            await(app, [&](const auto &next) { return next.session != applied->session; });
        test::require(!unloaded->completion,
                      "An observed character unload retained the previous command result");
        const auto reloaded = request(app, ern::ReloadPresets{}, retained);
        test::require(std::holds_alternative<std::monostate>(outcome(reloaded)) &&
                          reloaded->presets->size() == 1,
                      "A stale character view blocked reloading presets");
        view = request(app, ern::DeletePreset{"demo"}, retained);
        test::require(
            std::holds_alternative<ern::DeletedPresetResult>(outcome(view)) &&
                view->presets->empty() && saved->presets->size() == 1,
            "A stale character view blocked deleting a preset or changed a retained view");
        test::require(!fixture.caller_access, "Memory access escaped onto the calling thread");
    }
    test::require(retained->items().find(0x80000000u | 102u) &&
                      retained->assets().item_names.at(102) == "Fixture relic",
                  "A retained view referenced destroyed application resources");
}

void stale_equipment_and_sessions() {
    Fixture fixture;
    ern::EditorApplication app;
    app.initialize(fixture.environment());
    app.start();
    auto reviewed = request(app, ern::SetEffect{0, {0, ern::EffectField::Effect}, 7000400});
    fixture.put(test::Fixture::base + 0x3000 + 0x18,
                ern::Effects{{7000401, UINT32_MAX}, {7000601, UINT32_MAX}, {7001802, UINT32_MAX}});
    require_stale(request(app, ern::ApplyDrafts{}, reviewed));
    require_stale(request(app, ern::SavePreset{"demo"}, reviewed));
    require_stale(request(app, ern::UndoEdit{}, reviewed));
    request(app, ern::DiscardDrafts{});
    reviewed = request(app, ern::SetEffect{0, {0, ern::EffectField::Effect}, 7000400});
    fixture.put(test::Fixture::base + 0x1000 + ern::game_layout::equipped_relics,
                std::uint32_t{0xC0800001});
    require_stale(request(app, ern::ApplyDrafts{}, reviewed));
    test::require(fixture.writes == 0 && fixture.journal_size() == 0,
                  "A queued command accepted a reused inventory index with a new handle");
    request(app, ern::DiscardDrafts{});
    reviewed = request(app, ern::SetEffect{0, {0, ern::EffectField::Effect}, 7000400});
    fixture.put(test::Fixture::base + 0x308, ern::Address{0});
    request(app, ern::RefreshInspection{});
    fixture.put(test::Fixture::base + 0x308, test::Fixture::base + 0x1000);
    const auto reloaded = request(app, ern::RefreshInspection{}, reviewed);
    test::require(std::holds_alternative<std::monostate>(outcome(reloaded)) &&
                      reloaded->session != reviewed->session && reloaded->review.relic_count == 0,
                  "An observed unload retained drafts when owner addresses were reused");
    require_stale(request(app, ern::ApplyDrafts{}, reviewed));
    test::require(fixture.writes == 0 && fixture.journal_size() == 0,
                  "Stale equipment or a stale session changed memory or the journal");
}

void discard_rebases_current_equipment() {
    for (const int change : {0, 1, 2}) {
        Fixture fixture;
        ern::EditorApplication app;
        app.initialize(fixture.environment());
        app.start();
        auto view = request(app, ern::SetEffect{0, {0, ern::EffectField::Effect}, 7000400});
        const auto handle = view->drafts[0]->original.handle;
        if (change == 0)
            fixture.put(test::Fixture::base + 0x3000 + ern::game_layout::item_effects,
                        std::uint32_t{7000402});
        else
            fixture.put(test::Fixture::base + 0x1000 + ern::game_layout::equipped_relics,
                        change == 1 ? handle ^ 0x10000u : 0u);
        view = request(app, ern::RefreshInspection{});
        test::require(view->review.blocked &&
                          view->review.blocked->rejection.reason == ern::EditRejectReason::Stale,
                      "External equipment change did not preserve and block the dirty draft");
        const auto unchanged_memory = fixture.bytes();
        const auto discarded = request(app, ern::DiscardDrafts{}, view);
        const auto &equipped = std::get<ern::EquippedRelics>(discarded->inspection);
        test::require(std::holds_alternative<std::monostate>(outcome(discarded)) &&
                          discarded->review.relic_count == 0 && !discarded->review.blocked &&
                          (equipped.slots[0]
                               ? discarded->drafts[0] &&
                                     discarded->drafts[0]->original == *equipped.slots[0] &&
                                     discarded->drafts[0]->effects == equipped.slots[0]->effects
                               : !discarded->drafts[0]),
                      "Discard published a clean draft for the previous relic or empty slot");
        if (equipped.slots[0]) {
            const auto selected =
                request(app, ern::SetEffect{0, {0, ern::EffectField::Effect}, 7000400}, discarded);
            test::require(std::holds_alternative<std::monostate>(outcome(selected)) &&
                              selected->review.relic_count == 1,
                          "The first selection after Discard rejected its freshly published draft");
        }
        test::require(fixture.bytes() == unchanged_memory && fixture.writes == 0 &&
                          fixture.journal_size() == 0,
                      "Discard or its next selection changed memory or the journal");
    }

    Fixture fixture;
    ern::EditorApplication app;
    app.initialize(fixture.environment());
    app.start();
    auto view = request(app, ern::SetEffect{0, {0, ern::EffectField::Effect}, 7000400});
    const auto session = view->session;
    const auto original = view->drafts[0]->original;
    const auto record_pointer = test::Fixture::base + 0x100 + ern::game_layout::inventory_entries +
                                original.inventory_index() * ern::game_layout::inventory_stride;
    fixture.put(record_pointer, ern::Address{1});
    view = request(app, ern::RefreshInspection{});
    test::require(std::holds_alternative<ern::InspectionMessage>(view->inspection) &&
                      view->session == session && view->review.relic_count == 1,
                  "An unreadable inventory unexpectedly unloaded or discarded the draft");
    view = request(app, ern::DiscardDrafts{}, view);
    test::require(std::holds_alternative<std::monostate>(outcome(view)) &&
                      view->review.relic_count == 0 && view->drafts[0] &&
                      view->drafts[0]->effects == original.effects,
                  "Discard lost its intent while equipment was unreadable");
    fixture.put(record_pointer, test::Fixture::base + 0x3000);
    fixture.put(test::Fixture::base + 0x3000 + ern::game_layout::item_effects,
                std::uint32_t{7000402});
    view = request(app, ern::RefreshInspection{});
    const auto &equipped = std::get<ern::EquippedRelics>(view->inspection);
    test::require(view->session == session && view->review.relic_count == 0 &&
                      view->drafts[0]->original == *equipped.slots[0] &&
                      view->drafts[0]->effects == equipped.slots[0]->effects &&
                      fixture.writes == 0 && fixture.journal_size() == 0,
                  "A discarded unreadable draft did not rebase when equipment became readable");
}

void blocked_io_and_fresh_checks() {
    Fixture fixture;
    const auto source = fixture.directory / "regulation.bin";
    {
        const auto bytes = test::regulation::rolled_relics();
        std::ofstream file(source, std::ios::binary);
        file.write(reinterpret_cast<const char *>(bytes.data()),
                   static_cast<std::streamsize>(bytes.size()));
    }
    std::mutex gate;
    std::condition_variable changed;
    bool blocked = false, entered = false;
    std::atomic<bool> refuse = false;
    auto environment = fixture.environment();
    environment.rules = ern::FileRuleSource{
        source, [&](const auto &path) -> std::variant<ern::FileContent, ern::FileError> {
            {
                std::unique_lock lock(gate);
                if (blocked) {
                    entered = true;
                    changed.notify_all();
                    changed.wait_for(lock, 3s, [&] { return !blocked; });
                }
            }
            return refuse ? std::variant<ern::FileContent, ern::FileError>{ern::FileError{
                                "Injected source failure"}}
                          : ern::read_file(path);
        }};
    ern::EditorApplication app;
    app.initialize(std::move(environment));
    app.start();
    const auto reviewed = request(app, ern::SetEffect{0, {0, ern::EffectField::Effect}, 7000400});
    {
        std::lock_guard lock(gate);
        blocked = true;
    }
    const auto operation = app.submit(*reviewed, ern::ApplyDrafts{});
    bool reader_blocked;
    {
        std::unique_lock lock(gate);
        reader_blocked = changed.wait_for(lock, 2s, [&] { return entered; });
    }
    auto drawing = std::async(std::launch::async, [&] {
        for (int i = 0; i < 100; ++i)
            test::require(app.view()->items().find(0x80000000u | 102u) != nullptr,
                          "Published rules disappeared");
        app.log("A hook can enqueue a log while storage is blocked");
        return !app.submit(*reviewed, ern::ReloadPresets{}).has_value();
    });
    const bool responsive = drawing.wait_for(1s) == std::future_status::ready;
    {
        std::lock_guard lock(gate);
        blocked = false;
    }
    changed.notify_all();
    const bool refused_second = drawing.get();
    test::require(operation && reader_blocked && responsive && refused_second,
                  "Blocked storage stalled drawing/logging or accepted overlapping commands");
    const auto applied = await(app, [&](const auto &view) {
        return !app.commands_blocked() && view.completion &&
               view.completion->operation == *operation;
    });
    require_applied(applied);
    const auto &effects = applied->drafts[0]->effects;
    const auto effect = std::find_if(effects.rows.begin(), effects.rows.end(),
                                     [](const auto &row) { return row.effect == 7000400u; });
    test::require(effect != effects.rows.end(),
                  "The applied effect disappeared after canonical ordering");
    const auto staged =
        request(app, ern::SetEffect{0,
                                    {static_cast<std::size_t>(effect - effects.rows.begin()),
                                     ern::EffectField::Effect},
                                    7000401});
    test::require(staged->review.relic_count == 1 && !staged->review.blocked,
                  "The source-failure test did not begin with a valid pending edit");
    const auto before = fixture.bytes();
    const auto journal_size = fixture.journal_size();
    refuse = true;
    const auto rejected = request(app, ern::ApplyDrafts{}, staged);
    const auto &result = std::get<ern::AppliedDrafts>(outcome(rejected)).result;
    test::require(result.failure &&
                      std::get<ern::EditRejected>(result.failure->failure).reason ==
                          ern::EditRejectReason::RulesUnavailable &&
                      fixture.bytes() == before && fixture.writes == 1 &&
                      fixture.journal_size() == journal_size,
                  "A failed fresh source check authorized a cached edit or journal entry");
    refuse = false;
    test::require(request(app, ern::RefreshInspection{})->editing_supported(),
                  "A recovered source could not unlock the unchanged rules");
    test::require(!fixture.caller_access, "Storage commands used memory on the calling thread");
}

void display_assets_follow_accepted_rules() {
    Fixture fixture;
    const auto game_root = fixture.memory.roots.game_data_global;
    fixture.put(game_root, ern::Address{0});
    constexpr ern::IconKey first{ern::IconKind::Status, 41001};
    constexpr ern::IconKey second{ern::IconKind::Status, 41002};
    constexpr ern::IconKey rejected{ern::IconKind::Status, 41003};
    std::atomic<unsigned int> revision = 0, loads = 0;
    std::array rules{
        test::regulation::rolled_relics(first.id), test::regulation::rolled_relics(first.id),
        test::regulation::rolled_relics(second.id), test::regulation::rolled_relics(rejected.id)};
    rules[1].push_back(0);
    auto environment = fixture.environment();
    environment.rules = ern::FileRuleSource{
        fixture.directory / "regulation.bin",
        [&](const auto &path) -> std::variant<ern::FileContent, ern::FileError> {
            const auto current = revision.load();
            if (!current)
                return ern::FileError{"Missing fixture rules"};
            return ern::FileContent{path, std::to_string(current), rules.at(current - 1)};
        }};
    environment.load_assets = [&](std::span<const ern::IconKey> keys) {
        if (std::this_thread::get_id() == fixture.caller)
            fixture.caller_access = true;
        ++loads;
        ern::GameAssets assets;
        for (auto icon : {first, second, rejected})
            if (std::find(keys.begin(), keys.end(), icon) != keys.end())
                assets.cells.emplace(icon, 0);
        return assets;
    };
    ern::EditorApplication app;
    app.initialize(std::move(environment));
    app.start();
    const auto missing = idle(app);
    test::require(missing->source_hash.empty() && missing->assets().cells.empty() && loads == 1,
                  "Startup with missing rules requested a rule icon");
    revision = 1;
    const auto recovered = await(app, [](const auto &view) { return view.source_hash == "1"; });
    test::require(recovered->presentation().effect_cell(7000400) == 0u && loads == 2 &&
                      missing->assets().cells.empty(),
                  "Recovering rules did not publish the newly requested icon");
    revision = 2;
    const auto unchanged = request(app, ern::RefreshInspection{});
    test::require(unchanged->source_hash == "2" && unchanged->resources == recovered->resources &&
                      loads == 2,
                  "Rules with the same icon keys caused another extraction");
    revision = 3;
    const auto updated = request(app, ern::RefreshInspection{});
    test::require(updated->source_hash == "3" && updated->assets().cells.contains(second) &&
                      !updated->assets().cells.contains(first) && loads == 3,
                  "Changed pre-bind rules did not refresh their display assets");
    fixture.put(game_root, ern::Address{test::Fixture::base + 0x300});
    test::require(request(app, ern::RefreshInspection{})->editing_supported(),
                  "The asset fixture failed to bind valid rules");
    revision = 4;
    const auto locked = request(app, ern::RefreshInspection{});
    test::require(!locked->editing_supported() && locked->rule_diagnostics.detected_hash == "4" &&
                      locked->source_hash == "3" && locked->resources == updated->resources &&
                      loads == 3 && !fixture.caller_access,
                  "Rejected post-bind rules replaced assets or extracted them on the caller");
}

void boundary_failures() {
    Fixture fixture;
    {
        auto environment = fixture.environment();
        environment.journal_name = "missing/edits.jsonl";
        ern::EditorApplication app;
        app.initialize(std::move(environment));
        app.start();
        request(app, ern::SetEffect{0, {0, ern::EffectField::Effect}, 7000400});
        const auto rejected = request(app, ern::ApplyDrafts{});
        const auto &result = std::get<ern::AppliedDrafts>(outcome(rejected)).result;
        test::require(result.failure &&
                          std::get<ern::EditRejected>(result.failure->failure).reason ==
                              ern::EditRejectReason::JournalOpen &&
                          fixture.writes == 0,
                      "A journal failure crossed the application write boundary");
    }
    {
        std::ofstream file(fixture.directory / "presets");
        file << "This is a file, not a preset directory.";
    }
    {
        ern::EditorApplication app;
        app.initialize(fixture.environment());
        app.start();
        const auto view = idle(app);
        test::require(view->preset_error == ern::PresetStoreError::Read && view->presets->empty(),
                      "An unreadable preset directory was presented as an empty success");
    }
    {
        auto environment = fixture.environment();
        environment.locate_roots = []() -> std::variant<ern::RelicRoots, std::string> {
            throw std::runtime_error("Injected startup failure");
        };
        ern::EditorApplication app;
        app.initialize(std::move(environment));
        app.start();
        const auto stopped =
            await(app, [](const auto &view) { return !view.application_error.empty(); });
        test::require(app.commands_blocked() && !stopped->editing_supported() &&
                          !app.submit(*stopped, ern::RefreshInspection{}),
                      "A stopped worker accepted commands or retained editing authority");
    }
}

void sort_unsorted_slot() {
    Fixture fixture;
    const ern::Effects unsorted{
        {7001802, UINT32_MAX}, {7000602, UINT32_MAX}, {7000401, UINT32_MAX}};
    const ern::Effects sorted{{7000401, UINT32_MAX}, {7000602, UINT32_MAX}, {7001802, UINT32_MAX}};
    fixture.put(test::Fixture::base + 0x3000 + ern::game_layout::item_effects,
                std::array<std::uint32_t, 3>{7001802, 7000602, 7000401});
    ern::EditorApplication app;
    app.initialize(fixture.environment());
    app.start();
    const auto initial = idle(app);
    test::require(initial->drafts[0]->effects == unsorted && initial->review.relic_count == 0,
                  "The unsorted fixture relic was not loaded as clean");
    const auto staged = request(app, ern::SortSlot{0});
    test::require(std::holds_alternative<std::monostate>(outcome(staged)) &&
                      staged->drafts[0]->effects == sorted && staged->review.relic_count == 1 &&
                      !staged->review.blocked,
                  "SortSlot did not stage the canonical effect order");
    const auto applied = request(app, ern::ApplyDrafts{});
    require_applied(applied);
    test::require(std::get<ern::EquippedRelics>(applied->inspection).slots[0]->effects == sorted &&
                      applied->drafts[0]->effects == sorted,
                  "Applying a sorted slot did not write the canonical effect order");
    const auto invalid_draft =
        request(app, ern::SetEffect{0, {1, ern::EffectField::Effect}, 7000401});
    test::require(invalid_draft->review.blocked.has_value(),
                  "Duplicate effects did not block review");
    const auto rejected = request(app, ern::SortSlot{0});
    test::require(std::holds_alternative<ern::EditRejected>(outcome(rejected)) &&
                      std::get<ern::EditRejected>(outcome(rejected)).reason ==
                          ern::EditRejectReason::Invalid,
                  "SortSlot accepted an invalid combination");
}

void stopped_after_startup() {
    Fixture fixture;
    auto environment = fixture.environment();
    std::atomic<bool> fail_read = false;
    environment.read = [read = std::move(environment.read), &fail_read](auto address, auto output) {
        if (fail_read)
            throw std::runtime_error("Injected polling failure");
        return read(address, output);
    };
    ern::EditorApplication app;
    app.initialize(std::move(environment));
    app.start();
    const auto previous = idle(app);
    test::require(previous->location == ern::EditLocation::RoundtableHold &&
                      previous->editing_supported(),
                  "The polling failure fixture was never ready");
    fail_read = true;
    const auto stopped =
        await(app, [](const auto &view) { return !view.application_error.empty(); });
    test::require(stopped->application_error.find("Injected polling failure") !=
                          std::string::npos &&
                      !stopped->editing_supported() && app.commands_blocked() &&
                      !app.submit(*previous, ern::RefreshInspection{}) &&
                      !app.submit(*stopped, ern::ReloadPresets{}),
                  "A stopped worker lost the polling error or accepted a command");
    test::require(stopped->session == previous->session &&
                      stopped->location == previous->location &&
                      stopped->rules == previous->rules && stopped->presets == previous->presets &&
                      previous->application_error.empty() && previous->editing_supported(),
                  "The terminal view did not preserve the last published diagnostics");
}

void import_preset_workflows() {
    Fixture fixture;
    ern::EditorApplication app;
    app.initialize(fixture.environment());
    app.start();
    const auto initial = idle(app);
    const ern::Preset shared{
        {ern::Effects{{7000400, UINT32_MAX}, {7000602, UINT32_MAX}, {7001802, UINT32_MAX}},
         ern::empty_effects, std::nullopt}};
    const ern::Preset expected_normalized{
        {ern::Effects{{7000400, UINT32_MAX}, {7000602, UINT32_MAX}, {7001802, UINT32_MAX}}}};
    const ern::Preset replacement{
        {ern::Effects{{7000401, UINT32_MAX}, {7000601, UINT32_MAX}, {7001801, UINT32_MAX}}}};

    const auto empty_rejected = request(app, ern::ImportPreset{"empty", ern::Preset{}});
    const auto *rejected = std::get_if<ern::EditRejected>(&outcome(empty_rejected));
    test::require(rejected && rejected->reason == ern::EditRejectReason::Invalid &&
                      empty_rejected->presets->empty(),
                  "Importing an empty preset was not rejected");

    const auto invalid_name = request(app, ern::ImportPreset{"../bad", shared});
    test::require(std::get<ern::PresetStoreError>(outcome(invalid_name)) ==
                          ern::PresetStoreError::InvalidName &&
                      invalid_name->presets->empty(),
                  "Importing with an invalid name did not report InvalidName");

    // Mutate character session before submitting with the stale initial view:
    // ImportPreset is ActionFreshness::Independent and must still succeed without writing memory.
    fixture.put(test::Fixture::base + 0x308, ern::Address{0});
    await(app, [&](const auto &next) { return next.session != initial->session; });
    const auto imported = request(app, ern::ImportPreset{"SharedBuild", shared}, initial);
    const auto *saved = std::get_if<ern::SavedPresetResult>(&outcome(imported));
    test::require(saved && saved->name == "SharedBuild" && saved->count == 1 &&
                      imported->presets->size() == 1 &&
                      imported->presets->front().name == "SharedBuild" &&
                      imported->presets->front().contents == expected_normalized &&
                      fixture.writes == 0 && fixture.journal_size() == 0,
                  "Importing a preset failed, lost normalization, or touched game memory");

    const auto duplicate = request(app, ern::ImportPreset{"sharedbuild", replacement}, initial);
    test::require(std::get<ern::PresetStoreError>(outcome(duplicate)) ==
                          ern::PresetStoreError::AlreadyExists &&
                      duplicate->presets->front().contents == expected_normalized,
                  "Implicit import overwrote a Windows case alias");

    const auto replaced = request(
        app, ern::ImportPreset{"SharedBuild", replacement, ern::PresetSaveMode::Replace}, initial);
    const auto *replaced_result = std::get_if<ern::SavedPresetResult>(&outcome(replaced));
    test::require(replaced_result && replaced_result->name == "SharedBuild" &&
                      replaced->presets->front().contents == replacement,
                  "Explicit import replacement did not publish updated contents");

    const auto deleted = request(app, ern::DeletePreset{"SharedBuild"}, initial);
    test::require(std::holds_alternative<ern::DeletedPresetResult>(outcome(deleted)) &&
                      deleted->presets->empty(),
                  "Could not clean up imported preset");
}
} // namespace

int main() {
    return test::run(
        "application workflows, immutable views, stale commands, nonblocking IO and boundary failures",
        [] {
            unsupported_preset_filenames();
            workflows();
            stale_equipment_and_sessions();
            discard_rebases_current_equipment();
            blocked_io_and_fresh_checks();
            display_assets_follow_accepted_rules();
            boundary_failures();
            sort_unsorted_slot();
            stopped_after_startup();
            import_preset_workflows();
        });
}

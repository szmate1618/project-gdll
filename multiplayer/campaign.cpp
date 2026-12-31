#include "campaign.hpp"
#include "campaign_checkpoint.hpp"
#include "application_paths.hpp"
#include "compressed_map.hpp"
#include "race_level.hpp"
#include "inventory/inventory_config.hpp"
#include "inventory/item_config.hpp"
#include "json.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <fstream>
#include <limits>
#include <random>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#endif

namespace multiplayer {
namespace {
bool validId(const std::string& id) {
    return !id.empty() && id.size() <= 64 && std::all_of(id.begin(),id.end(),[](char c) {
        return (c>='0' && c<='9') || (c>='a' && c<='z') || c=='-';
    });
}
void validate(const CampaignRun& run) {
    if (!validId(run.id) || run.name.empty() || run.name.size()>64 ||
        run.name.find_first_of("\r\n\t")!=std::string::npos || run.completed>campaignMissionCount || run.lastPlayed<0)
        throw std::runtime_error("Invalid campaign run");
}
std::int64_t playedTime() {
    const auto now=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    // Launches within one clock tick still need a strict order across save objects.
    static std::atomic<std::int64_t> previous{0};
    auto observed=previous.load(std::memory_order_relaxed);
    for (;;) {
        const auto next=std::max<std::int64_t>(now,observed+1);
        if (previous.compare_exchange_weak(observed,next,std::memory_order_relaxed)) return next;
    }
}
}
std::filesystem::path campaignSaveDirectory() { return userDataDirectory()/"campaigns/mariabesnyo"; }
CampaignSaves::CampaignSaves(std::filesystem::path directory) : directory_(std::move(directory)) {}
std::filesystem::path CampaignSaves::path(const std::string& id) const {
    if (!validId(id)) throw std::runtime_error("Invalid campaign save ID");
    return directory_/(id+".json");
}
CampaignRun CampaignSaves::read(const std::string& id) const {
    const auto file=path(id);
    if (std::filesystem::file_size(file)>64*1024*1024) throw std::runtime_error("Campaign save is too large");
    std::ifstream input(file);
    if (!input) throw std::runtime_error("Cannot read campaign save");
    const auto data=nlohmann::json::parse(input);
    const auto& version=data.at("version");
    if (data.at("schema")!="godollo.campaign-run" || (version!=1 && version!=2 && version!=3) ||
        data.at("campaign")!="mariabesnyo" || !data.at("completed").is_number_unsigned() ||
        data.at("completed").get<std::uint64_t>()>campaignMissionCount)
        throw std::runtime_error("Unsupported campaign save");
    CampaignRun run{data.at("id").get<std::string>(),data.at("name").get<std::string>(),data.at("completed").get<std::uint32_t>()};
    if (const auto played=data.find("last_played"); played!=data.end()) {
        if (!played->is_number_integer() || (played->is_number_unsigned() &&
            played->get<std::uint64_t>()>std::uint64_t(std::numeric_limits<std::int64_t>::max())))
            throw std::runtime_error("Invalid campaign last-played time");
        run.lastPlayed=played->get<std::int64_t>();
    }
    run.archived=data.value("archived",false);
    run.singlePlayer=data.value("single_player",false);
    if (version!=1) {
        run.checkpoint=data.at("state").get<std::string>();
        run.baseline=data.at("baseline").get<std::string>();
    }
    if (version==3) {
        const auto& last=data.at("last_item_id");
        if (!last.is_number_unsigned()) throw std::runtime_error("Invalid campaign item ID");
        run.lastItemId=last.get<std::uint64_t>();
    }
    validate(run);
    if (run.id!=id) throw std::runtime_error("Campaign save ID does not match its filename");
    return run;
}
std::vector<CampaignRun> CampaignSaves::list() const {
    std::vector<CampaignRun> runs;
    if (!std::filesystem::exists(directory_)) return runs;
    for (const auto& entry:std::filesystem::directory_iterator(directory_))
        if (entry.is_regular_file() && entry.path().extension()==".json") runs.push_back(read(entry.path().stem().string()));
    std::sort(runs.begin(),runs.end(),[](const auto& a,const auto& b) {
        if (a.lastPlayed!=b.lastPlayed) return a.lastPlayed>b.lastPlayed;
        return a.name==b.name ? a.id<b.id : a.name<b.name;
    });
    return runs;
}
void CampaignSaves::write(const CampaignRun& run) const {
    validate(run);
    std::filesystem::create_directories(directory_);
    const auto file=path(run.id);
    auto temporary=file; temporary+=".tmp";
    {
        std::ofstream output(temporary,std::ios::trunc);
        output << nlohmann::json{{"schema","godollo.campaign-run"},{"version",3},{"campaign","mariabesnyo"},
            {"state",run.checkpoint},{"baseline",run.baseline},{"last_item_id",run.lastItemId},
            {"id",run.id},{"name",run.name},{"completed",run.completed},{"last_played",run.lastPlayed},
            {"archived",run.archived},{"single_player",run.singlePlayer}}.dump(2) << '\n';
        output.close();
        if (!output) throw std::runtime_error("Cannot save campaign progress");
    }
#ifdef _WIN32
    if (!MoveFileExW(temporary.c_str(),file.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
        throw std::runtime_error("Cannot replace campaign save");
#else
    std::filesystem::rename(temporary,file);
#endif
}
CampaignRun CampaignSaves::create(const std::string& name) const {
    CampaignRun run;
    run.name=name;
    std::random_device random;
    do { run.id=std::to_string(std::chrono::system_clock::now().time_since_epoch().count())+"-"+std::to_string(random()); }
    while (std::filesystem::exists(path(run.id)));
    write(run); return run;
}
CampaignRun CampaignSaves::rename(const std::string& id,const std::string& name) const {
    auto run=read(id); run.name=name; write(run); return run;
}
CampaignRun CampaignSaves::setArchived(const std::string& id,bool archived) const {
    auto run=read(id); run.archived=archived; write(run); return run;
}
void CampaignSaves::remove(const std::string& id) const {
    if (!std::filesystem::remove(path(id))) throw std::runtime_error("Campaign run no longer exists");
}
CampaignRun CampaignSaves::played(const std::string& id,bool singlePlayer) const {
    auto run=read(id);
    if (run.archived) throw std::runtime_error("Restore this archived run before continuing it.");
    run.lastPlayed=playedTime(); run.singlePlayer=singlePlayer; write(run); return run;
}
CampaignRun CampaignSaves::current(const CampaignRun& previous) const {
    auto run=read(previous.id);
    if (previous.completed!=run.completed || previous.checkpoint!=run.checkpoint ||
        previous.baseline!=run.baseline || previous.lastItemId!=run.lastItemId)
        throw std::runtime_error("Campaign progress changed; reopen this run");
    return run;
}
void CampaignSaves::recordItems(CampaignRun& previous,std::uint64_t lastItemId) const {
    if (previous.lastItemId==lastItemId) return;
    auto run=current(previous);
    if (lastItemId<run.lastItemId) throw std::runtime_error("Cannot reuse campaign item IDs");
    run.lastItemId=lastItemId;
    write(run);
    previous=std::move(run);
}
CampaignRun CampaignSaves::checkpoint(const CampaignRun& previous,std::string state,std::string baseline,bool advance) const {
    auto run=current(previous);
    if (advance && run.completed>=campaignMissionCount) throw std::runtime_error("Campaign already completed");
    // Both the retry and reset images must be readable before replacing a good save.
    decodeCheckpoint(state);
    if (baseline!=run.baseline && baseline!=run.checkpoint) decodeCheckpoint(baseline);
    run.checkpoint=std::move(state);
    run.baseline=std::move(baseline);
    if (advance) ++run.completed;
    run.lastPlayed=playedTime();
    write(run);
    return run;
}
CampaignRun CampaignSaves::complete(const std::string& id,std::uint32_t mission) const {
    auto run=read(id);
    if (mission!=run.completed || mission>=campaignMissionCount) throw std::runtime_error("Campaign progress changed; reopen this run");
    return checkpoint(run,run.checkpoint,{},true);
}
std::string campaignMissionTitle(std::uint32_t mission) {
    if (mission>=campaignMissionCount) return "Campaign completed";
    return "0"+std::to_string(mission+1)+" / "+campaignConfig().missions[mission].title;
}
std::string campaignMissionBriefing(std::uint32_t mission) {
    if (mission>=campaignMissionCount) return "All three missions are complete. Create another named run to play again.";
    return campaignConfig().missions[mission].briefing;
}
void configureCampaign(Options& options) {
    options.campaignMode=true;
    options.raceMode=options.arenaMode=false;
    options.proceduralRace.reset(); options.proceduralRaceData.reset(); options.raceCheckpoints.clear();
    options.sessionLevel=campaignConfig().level;
    options.map=resolveSessionLevel(options.map,options.sessionLevel);
    auto navigation=viewer::logicalMapPath(options.map);
    if (!std::filesystem::is_regular_file(navigation.replace_extension(".navmesh")))
        throw std::runtime_error("Máriabesnyő needs prepared navigation beside the campaign map.");
    for (const auto& image : campaignConfig().densityImages())
        if (!std::filesystem::is_regular_file(image))
            throw std::runtime_error("Missing campaign density image: " + image.u8string());
    options.cars=true; options.birds=false; options.dogCount=0;
    options.zombieCount=campaignConfig().slots; options.replicaZombieCount.reset(); options.spawn.reset();
}
viewer::PlayerInventory campaignInventory(const std::filesystem::path& root) {
    auto initial=viewer::loadPlayerInventory(root);
    viewer::InventoryContents contents;
    auto definitions=std::make_shared<std::map<std::string,viewer::Item>>(*initial.definitions());
    for (const auto* id:viewer::weaponIds) definitions->emplace(id,viewer::loadItem(root/"storage/weapons",id));
    for (const auto* id:{"smg_rounds","pistol_rounds","shotgun_shells","he_grenades"})
        definitions->emplace(id,viewer::loadItem(root/"storage/ammo",id));
    for (const auto* id:{"bandage","advanced_bandage","painkiller","splint"})
        definitions->emplace(id,viewer::loadItem(root/"storage/medical",id));
    contents.definitions=std::move(definitions); contents.skills=initial.skills();
    contents.hotbar[0]="skill:punch";
    contents.hotbar[7]="skill:kick";
    return {initial.storage(),std::move(contents)};
}
viewer::Weapons campaignWeapons(const std::filesystem::path& root) {
    viewer::Weapons weapons(root/"storage/weapons",root/"inventory.toml",true);
    weapons.synchronizeOwnership(campaignInventory(root),viewer::punchSlot,0);
    weapons.retainOnly(viewer::punchSlot,viewer::kickSlot);
    return weapons;
}
} // namespace multiplayer

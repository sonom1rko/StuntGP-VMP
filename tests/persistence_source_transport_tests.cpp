#include "sgn/persistence_file_service.hpp"
#include <chrono>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

// NEW (porting macOS/Linux): the Win32 error codes that the source transports
// report to 4699D7. Expected values are the Win32 API results, so the same
// test on Windows checks the expectations and on POSIX checks the translation.
namespace {
using namespace sgn;
unsigned checks{};
void require(bool condition,const char* message){if(!condition)throw std::runtime_error(message);++checks;}
void write_file(const std::filesystem::path& path,std::size_t size){std::ofstream out(path,std::ios::binary);out<<std::string(size,'x');require(bool(out),"fixture write failed");}
struct Reports{std::vector<std::uint32_t> codes;std::function<void(std::uint32_t)> sink(){return [this](std::uint32_t e){codes.push_back(e);};}};
}
int main()try{
    const auto temporary=std::filesystem::canonical(std::filesystem::temp_directory_path());
    const auto stamp=std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    const auto root=temporary/("SGN-persistence-transport-"+stamp);
    require(std::filesystem::create_directory(root),"fixture directory already exists");
    {
        PersistenceFileService service(root);Reports r;
        require(service.source_create_card(2,r.sink())==8&&r.codes==std::vector<std::uint32_t>{3},"CreateDirectoryW without save/: ERROR_PATH_NOT_FOUND");
        r.codes.clear();require(service.source_card_used_bytes(2,r.sink())==0xffffffffu&&r.codes.empty(),"missing card: no enumeration, no report");
        service.format_card(0);
        require(service.source_create_card(0,r.sink())==8&&r.codes==std::vector<std::uint32_t>{183},"existing card: ERROR_ALREADY_EXISTS");
        r.codes.clear();require(service.source_create_card(1,r.sink())==0&&r.codes.empty()&&service.card_directory_exists(1),"new card created without report");
        const auto card=root/"save"/"card00";
        require(service.source_card_used_bytes(0,r.sink())==0&&r.codes==std::vector<std::uint32_t>{18},"empty card: ERROR_NO_MORE_FILES after enumeration");
        write_file(card/"setup.bin",3000);write_file(card/"ghost1.bin",123);std::filesystem::create_directory(card/"nested");write_file(card/"nested"/"skipped.bin",999);
        r.codes.clear();require(service.source_card_used_bytes(0,r.sink())==3123&&r.codes==std::vector<std::uint32_t>{18},"file sizes summed, directories skipped, no recursion");
        require(service.source_setup_exists(0)&&!service.source_setup_exists(1),"setup.bin attributes");
        require(service.source_replay_exists(0,"ghost1.bin")&&!service.source_replay_exists(0,"ghost2.bin"),"replay attributes");
        const auto native=service.source_replay_native_path(0,"ghost1.bin");const auto expected=(card/"ghost1.bin").string();
        require(native.size()==expected.size()+1&&native.back()==0&&std::equal(expected.begin(),expected.end(),native.begin()),"NUL-terminated native path bytes");
    }
    require(std::filesystem::weakly_canonical(root)==root&&root.parent_path()==temporary,"fixture root changed before cleanup");
    std::filesystem::remove_all(root);require(!std::filesystem::exists(root),"fixture cleanup failed");
    std::cout<<"{\"passed\":true,\"checks\":"<<checks<<"}\n";return 0;
}catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}

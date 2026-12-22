#include <iostream>
#include <array>
#include <fstream>
#include <filesystem>
#if !defined(_WIN32)
#include <unistd.h>
#endif
#include <string>
#include <thread>
#include <chrono>
// Controlled child process for pipe-capacity, failure and deadline tests.
int main(int argc,char** argv) {
    const std::string mode=argc>1?argv[1]:"";
#if !defined(_WIN32)
    if(std::filesystem::path(argv[0]).filename()=="fluxengine-refresh-fixture") {
        std::ifstream parameters(std::filesystem::path(argv[0]).parent_path()/"refresh-fixture.txt");
        std::string cli,replacement,image;
        if(!std::getline(parameters,cli)||!std::getline(parameters,replacement)||!std::getline(parameters,image))return 3;
        if(mode=="rm") {
            std::error_code error;
            std::filesystem::copy_file(replacement,image,std::filesystem::copy_options::overwrite_existing,error);
            if(error)return 4;
        }
        argv[0]=cli.data();
        ::execv(argv[0],argv);
        return 5;
    }
#endif
    if ((argc == 8 || argc == 9) && std::string(argv[2]) == "-c" && std::string(argv[3]) == "rolandd20") {
        const auto folder = std::filesystem::path(argv[0]).parent_path();
        const auto backing = folder / "physical-drive.img";
        const bool read = mode == "read" && argc == 9 && std::string(argv[4]) == "-s"
            && std::string(argv[5]) == "drive:1" && std::string(argv[6]) == "-o";
        const bool write = mode == "write" && argc == 8 && std::string(argv[4]) == "-i"
            && std::string(argv[6]) == "-d" && std::string(argv[7]) == "drive:1";
        if (read || write) {
            const auto commandLog = folder / "physical-commands.txt";
            std::ifstream history(commandLog);
            const std::string earlier{std::istreambuf_iterator<char>(history), {}};
            if (write && std::filesystem::exists(folder / "block-partial")) {
                std::array<char,512> sectorPrefix{};
                std::ifstream image(argv[5],std::ios::binary);
                if (!image.read(sectorPrefix.data(),sectorPrefix.size())) return 8;
                std::fstream media(backing,std::ios::binary|std::ios::in|std::ios::out);
                if (!media.write(sectorPrefix.data(),sectorPrefix.size())) return 8;
                media.close();
                if (!media) return 8;
                std::ofstream(commandLog,std::ios::app)<<mode<<'\n';
                std::this_thread::sleep_for(std::chrono::seconds(12));
                return 9;
            }
            std::ofstream(commandLog, std::ios::app) << mode << '\n';
            const auto phase = write ? "write" : earlier.empty() ? "preflight" : "verify";
            if (std::filesystem::exists(folder / (std::string("offline-") + phase))) {
                std::cerr<<"Drive disconnected";
                return 8;
            }
            if (std::filesystem::exists(folder / (std::string("block-") + phase)))
                std::this_thread::sleep_for(std::chrono::seconds(12));
            std::error_code error;
            if (write && std::filesystem::exists(folder / "reject-write")) {
                std::cerr << "Write protected";
                return 7;
            }
            if (read) {
                const std::string option = argv[8];
                const std::string prefix = "--decoder.write_csv_to=";
                if (option.rfind(prefix, 0) != 0) return 3;
                std::ofstream report(option.substr(prefix.size()));
                report << "\"Physical track\",\"Status\"\n";
                const bool badRead = std::filesystem::exists(folder / "bad-sector");
                for (int track = 0; track < 78; ++track) {
                    for (int sector = 0; sector < 12; ++sector) {
                        report << track << ",0," << sector << ',' << track
                               << ",0,0,0,0,0,0,0,256,"
                               << (badRead && track == 0 && sector == 0 ? "bad checksum" : "OK") << '\n';
                    }
                }
                std::filesystem::copy_file(backing, argv[7], std::filesystem::copy_options::overwrite_existing, error);
            } else std::filesystem::copy_file(argv[5], backing, std::filesystem::copy_options::overwrite_existing, error);
            return error ? 4 : 0;
        }
    }
    if(mode=="large"||mode=="excess") {
        const std::string data(mode=="large"?131072:1048577,'X');
        std::cout.write(data.data(),std::streamsize(data.size()));return 0;
    }
    // One native file encoded by a sentinel in a disposable test image.
    const auto executable=std::filesystem::path(argv[0]);
    if (executable.stem()=="native-fixture" && argc>=6 && std::string(argv[4])=="-i") {
        std::fstream image(argv[5],std::ios::in|std::ios::out|std::ios::binary);
        if (!image) return 3;
        image.seekg(501);
        const bool renamed=image.get()==42;
        if (mode=="ls") {
            std::cout<<(renamed?"TWO":"ONE")<<".333 1\n(1 files, 1 bytes)\n";
            return 0;
        }
        if (mode=="getfile" && argc==10) {
            if (std::filesystem::exists(executable.parent_path()/"disconnect-export")) return 8;
            return std::ofstream(argv[9],std::ios::binary).put(renamed?'B':'A') ? 0 : 4;
        }
        if (mode=="rm" && argc==8 && std::string(argv[7])=="ONE.333") {
            image.seekp(501).put(41);
            return image ? 0 : 4;
        }
        if (mode=="putfile" && argc==10 && image.seekg(501).get()==41 &&
            std::string(argv[9])=="TWO.333" && std::ifstream(argv[7]).get()=='B') {
            image.seekp(501).put(42);
            return image ? 0 : 4;
        }
        return 6;
    }
    if(mode=="ls" && argc==6) {
        const int scenario=std::ifstream(argv[5],std::ios::binary).get();
        if(scenario==1)for(int i=0;i<80;++i)std::cout<<"N"<<i<<".333 1\n";
        else if(scenario==2)std::cout<<"A.333 120000\nB.333 120000\n";
        else std::cout<<"A.333 1\nA.333 1\n";
        return 0;
    }
    if(mode=="format" && argc==5 && std::string(argv[4])=="--show-config") {
        std::cout<<"ROLAND 256 78";return 0;
    }
    if(mode=="wait") {std::this_thread::sleep_for(std::chrono::seconds(10));return 0;}
    if(mode=="error") {std::cerr<<"controlled CLI failure";return 7;}
    if(mode=="echo"&&argc==3){std::cout<<argv[2];return 0;}
    return 2;
}

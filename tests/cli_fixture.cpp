#include <iostream>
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
    if(mode=="large"||mode=="excess") {
        const std::string data(mode=="large"?131072:1048577,'X');
        std::cout.write(data.data(),std::streamsize(data.size()));return 0;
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

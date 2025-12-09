#include <iostream>
#include <string>
#include <filesystem>
#include <cstdlib>

namespace fs = std::filesystem;

void genBC() {
    std::string inputDir = "input";
    std::string bcDir = "bc";

    fs::create_directories(bcDir);

    for (const auto& entry : fs::directory_iterator(inputDir)) {
        if (entry.is_regular_file() && entry.path().extension() == ".c") {
            std::string filename = entry.path().stem();   // ex: "0001"
            std::string inputPath = entry.path().string();
            std::string outputPath = bcDir + "/" + filename + ".bc";

            std::string cmd = "clang -O0 -c -emit-llvm " + inputPath + " -o " + outputPath;
            std::cout << "Running: " << cmd << "\n";
            system(cmd.c_str());
        }
    }
}

void genOptimizationsLists() {
    std::string bcDir = "bc";

    fs::create_directories("o1");
    fs::create_directories("o2");
    fs::create_directories("o3");

    for (const auto& entry : fs::directory_iterator(bcDir)) {
        if (entry.is_regular_file() && entry.path().extension() == ".bc") {
            std::string filename = entry.path().stem(); // ex: "0001"
            std::string bcPath = entry.path().string();

            std::string o1Cmd = "opt --passes='default<O1>' --print-pipeline-passes "
                + bcPath + " > o1/" + filename + ".txt";

            std::string o2Cmd = "opt --passes='default<O2>' --print-pipeline-passes "
                + bcPath + " > o2/" + filename + ".txt";

            std::string o3Cmd = "opt --passes='default<O3>' --print-pipeline-passes "
                + bcPath + " > o3/" + filename + ".txt";

            std::cout << "Running: " << o1Cmd << "\n";
            system(o1Cmd.c_str());

            std::cout << "Running: " << o2Cmd << "\n";
            system(o2Cmd.c_str());

            std::cout << "Running: " << o3Cmd << "\n";
            system(o3Cmd.c_str());
        }
    }
}

int main() {
    genBC();
    genOptimizationsLists();
    return 0;
}
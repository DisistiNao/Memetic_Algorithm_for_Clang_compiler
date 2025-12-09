#include <iostream>
#include "evolutionary.hpp"

int main() {
    try {
        load_flags();
        runEvolutionaryProgramming("bc/0001");

        auto [o1, o2, o3] = testOptimizations("bc/0001");
    
        std::cout << "Resultados:" << std::endl;
        std::cout << "-O1: " << o1 << " segundos" << std::endl;
        std::cout << "-O2: " << o2 << " segundos" << std::endl;
        std::cout << "-O3: " << o3 << " segundos" << std::endl;
    } catch (const std::exception& e) {
        std::cerr << "Erro fatal: " << e.what() << std::endl;
        return 1;
    }
    
    return 0;
}
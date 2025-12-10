#include "plotting.hpp"
#include <iostream>
#include <vector>
#include <string>
#include <filesystem>
#include <fstream>
#include <cstdlib>

void plotting(double o1, double o2, double o3, double average, double best, std::string file) {
    std::filesystem::create_directory("images");
    
    std::ofstream script("temp_plot.gp");
    script << "set terminal pngcairo size 800,600 enhanced font 'Verdana,10'\n";
    script << "set output 'images/" << file << ".png'\n";
    script << "set title 'Análise de Resultados'\n";
    script << "set ylabel 'Valores'\n";
    script << "set style data histogram\n";
    script << "set style histogram cluster gap 1\n";
    script << "set style fill solid border -1\n";
    script << "set boxwidth 0.9\n";
    script << "plot '-' using 2:xtic(1) with histogram title 'Dados'\n";
    script << "O1 " << o1 << "\n";
    script << "O2 " << o2 << "\n";
    script << "O3 " << o3 << "\n";
    script << "Média " << average << "\n";
    script << "Melhor " << best << "\n";
    script << "e\n";
    script.close();
    
    system("gnuplot temp_plot.gp");
    
    remove("temp_plot.gp");
    
    std::cout << "Gráfico salvo em: images/" << file << ".png" << std::endl;
}
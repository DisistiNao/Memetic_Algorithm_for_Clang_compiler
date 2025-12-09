#include "evolutionary.hpp"
#include <random>
#include <tuple>
#include <vector>
#include "json.hpp"
#include <iostream>
#include <fstream>
#include <string>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <limits>
#include <cstdlib>
#include <memory>
#include "flagsgenerator.hpp"

using json = nlohmann::json;
namespace fs = std::filesystem;

// Variável global
std::vector<Item> FLAGS;

std::vector<std::vector<Item>> initiation_population(int n = 10);
double fitness(const std::vector<Item>& individual, const std::string& file);
std::vector<std::tuple<std::vector<Item>, double>> fit_population(const std::vector<std::vector<Item>>& population, const std::string& file);
std::tuple<std::vector<Item>, std::vector<Item>> select(const std::vector<std::tuple<std::vector<Item>, double>>& fit_pop);
std::tuple<std::vector<Item>, double> find_best(const std::vector<std::tuple<std::vector<Item>, double>>& fit_pop);
std::tuple<std::vector<Item>, std::vector<Item>> crossover(std::tuple<std::vector<Item>, std::vector<Item>>& chil);
std::tuple<std::vector<Item>, std::vector<Item>> mutation(std::tuple<std::vector<Item>, std::vector<Item>>& chil, float rate = 0.05);
std::tuple<std::vector<Item>, std::vector<Item>> random_descent(std::tuple<std::vector<Item>, std::vector<Item>>& chil, const std::string& file);
std::vector<std::tuple<std::vector<Item>, double>> survivors(std::vector<std::tuple<std::vector<Item>, double>>& fit_pop, std::vector<std::tuple<std::vector<Item>, double>>& chil_pop);

// Função para limpar a pasta util
void clearUtilFolder() {
    try {
        fs::path utilFolder = "util/";
        
        if (fs::exists(utilFolder) && fs::is_directory(utilFolder)) {
            for (const auto& entry : fs::directory_iterator(utilFolder)) {
                try {
                    if (fs::is_regular_file(entry.path())) {
                        fs::remove(entry.path());
                    }
                } catch (const std::exception& e) {
                    // Ignora erros na remoção de arquivos individuais
                }
            }
        }
    } catch (const std::exception& e) {
        std::cerr << "Erro ao limpar pasta util: " << e.what() << std::endl;
    }
}

// Função para executar comando e capturar saída
std::string exec_command(const std::string& cmd) {
    std::array<char, 128> buffer;
    std::string result;
    std::unique_ptr<FILE, decltype(&pclose)> pipe(popen(cmd.c_str(), "r"), pclose);
    
    if (!pipe) {
        throw std::runtime_error("popen() failed!");
    }
    
    while (fgets(buffer.data(), buffer.size(), pipe.get()) != nullptr) {
        result += buffer.data();
    }
    
    return result;
}

// Carrega as flags
void load_flags() {
    std::ifstream f("flags.json");
    if (!f.is_open()) {
        std::cerr << "Erro: não foi possível abrir flags.json" << std::endl;
        exit(1);
    }
    
    json j;
    f >> j;
    
    FLAGS.clear();
    
    for (const auto &entry : j["Flags"]) {
        FLAGS.push_back(parseItem(entry));
    }
    
    std::cout << "Carregadas " << FLAGS.size() << " flags" << std::endl;
}

// Função para validar flags antes de usar
bool validate_flags(const std::vector<Item>& flags) {
    if (flags.empty()) return false;
    
    // Converte para string
    std::string flag_str = itemsToFlagString(flags);
    
    // Verifica se há flags problemáticas
    if (flag_str.find("inline<only-mandatory>") != std::string::npos ||
        flag_str.find("wholeprogramdevirt") != std::string::npos) {
        return false;
    }
    
    return true;
}

// Fitness corrigido
double fitness(const std::vector<Item>& individual, const std::string& file) {
    // Valida as flags primeiro
    if (!validate_flags(individual)) {
        return 0.0;
    }
    
    std::string bcOut = "util/output.bc";
    std::string execOut = "util/output";
    std::string txtOut = "util/output.txt";
    
    // Limpa arquivos antigos
    clearUtilFolder();
    
    // Gera string de flags
    std::string flagsStr = itemsToFlagString(individual);
    
    // Comando opt - verifica se é válido primeiro
    std::string test_cmd = "opt --help-list 2>&1 | grep -q 'passes'";
    if (system(test_cmd.c_str()) != 0) {
        std::cerr << "Erro: opt não encontrado ou não suporta --passes" << std::endl;
        return 0.0;
    }
    
    // 1. Geração do .bc
    std::string cmd = "opt --passes=\"" + flagsStr + "\" " + file + ".bc -o " + bcOut + " 2>&1";
    std::string opt_output = exec_command(cmd);
    
    if (!opt_output.empty() && (opt_output.find("error") != std::string::npos || 
                                opt_output.find("invalid") != std::string::npos ||
                                opt_output.find("unknown") != std::string::npos)) {
        std::cerr << "Erro no opt: " << opt_output.substr(0, 100) << std::endl;
        clearUtilFolder();
        return 0.0;
    }
    
    // Verifica se o arquivo .bc foi criado
    if (!fs::exists(bcOut)) {
        std::cerr << "Erro: arquivo .bc não foi criado" << std::endl;
        clearUtilFolder();
        return 0.0;
    }
    
    // 2. Geração do executável
    std::string clang_cmd = "clang " + bcOut + " -o " + execOut + " 2>&1";
    std::string clang_output = exec_command(clang_cmd);
    
    if (!clang_output.empty() && clang_output.find("error") != std::string::npos) {
        std::cerr << "Erro no clang: " << clang_output.substr(0, 100) << std::endl;
        clearUtilFolder();
        return 0.0;
    }
    
    // 3. Execução com perf
    std::string perf_cmd = "perf stat -o " + txtOut + " " + execOut + " 2>&1";
    if (system(perf_cmd.c_str()) != 0) {
        std::cerr << "Erro no perf ou na execução" << std::endl;
    }
    
    // 4. Extrair tempo
    std::ifstream result_file(txtOut);
    std::string line;
    double time_value = 0.0;
    
    if (result_file.is_open()) {
        while (std::getline(result_file, line)) {
            if (line.find("seconds time elapsed") != std::string::npos) {
                std::istringstream iss(line);
                std::string time_str;
                iss >> time_str;
                
                // Substitui vírgula por ponto
                std::replace(time_str.begin(), time_str.end(), ',', '.');
                
                try {
                    time_value = std::stod(time_str);
                } catch (const std::exception& e) {
                    std::cerr << "Erro ao converter tempo: " << e.what() << std::endl;
                    time_value = 0.0;
                }
                break;
            }
        }
        result_file.close();
    }
    
    // Limpa os arquivos temporários
    clearUtilFolder();
    
    return time_value;
}

// População inicial
std::vector<std::vector<Item>> initiation_population(int n) {
    std::vector<std::vector<Item>> population;
    population.reserve(n);
    
    int attempts = 0;
    while (population.size() < (size_t)n && attempts < n * 10) {
        std::vector<Item> candidate = generateRandomFlags(FLAGS);
        
        // Garante que as flags são válidas
        if (validate_flags(candidate)) {
            population.push_back(candidate);
        }
        attempts++;
    }
    
    // Se não conseguiu gerar indivíduos válidos, usa flags mínimas
    if (population.empty()) {
        std::vector<Item> minimal_flags;
        // Adiciona algumas flags seguras
        for (const auto& flag : FLAGS) {
            if (flag.name.find("mem2reg") != std::string::npos ||
                flag.name.find("simplifycfg") != std::string::npos) {
                minimal_flags.push_back(flag);
                if (minimal_flags.size() >= 3) break;
            }
        }
        population.push_back(minimal_flags);
    }
    
    return population;
}

// Encontra o melhor indivíduo
std::tuple<std::vector<Item>, double> find_best(
    const std::vector<std::tuple<std::vector<Item>, double>>& fit_pop) {
    
    double best_value = std::numeric_limits<double>::max();
    std::vector<Item> best_individual;
    
    for (const auto& item : fit_pop) {
        double value = std::get<1>(item);
        if (value > 0.0 && value < best_value) {
            best_value = value;
            best_individual = std::get<0>(item);
        }
    }
    
    if (best_individual.empty()) {
        return std::make_tuple(std::vector<Item>(), 0.0);
    }
    
    return std::make_tuple(best_individual, best_value);
}

// Encontra o pior fitness válido
double find_worst(const std::vector<std::tuple<std::vector<Item>, double>>& fit_pop) {
    double worst_value = 0.0;
    
    for (const auto& item : fit_pop) {
        double value = std::get<1>(item);
        if (value > worst_value) {
            worst_value = value;
        }
    }
    
    return worst_value;
}

// Seleção por roleta
std::tuple<std::vector<Item>, std::vector<Item>> 
select(const std::vector<std::tuple<std::vector<Item>, double>>& fit_pop) {
    
    if (fit_pop.empty()) {
        return std::make_tuple(std::vector<Item>(), std::vector<Item>());
    }
    
    // Calcula a soma total dos fitness (invertido, pois menor é melhor)
    double worst = find_worst(fit_pop);
    if (worst == 0.0) worst = 1.0;
    
    std::vector<double> adjusted_fitness;
    double total_adjusted = 0.0;
    
    for (const auto& item : fit_pop) {
        double value = std::get<1>(item);
        if (value == 0.0) value = worst * 2; // Penaliza valores inválidos
        double adjusted = worst / value; // Inverte: melhor fitness -> maior valor
        adjusted_fitness.push_back(adjusted);
        total_adjusted += adjusted;
    }
    
    // Normaliza para probabilidades
    std::vector<double> probabilities;
    double cumulative = 0.0;
    
    for (double adj : adjusted_fitness) {
        cumulative += adj / total_adjusted;
        probabilities.push_back(cumulative);
    }
    
    // Seleciona dois pais
    std::vector<Item> parent1, parent2;
    double r1 = (double)rand() / RAND_MAX;
    double r2 = (double)rand() / RAND_MAX;
    
    for (size_t i = 0; i < probabilities.size(); i++) {
        if (r1 <= probabilities[i] && parent1.empty()) {
            parent1 = std::get<0>(fit_pop[i]);
        }
        if (r2 <= probabilities[i] && parent2.empty()) {
            parent2 = std::get<0>(fit_pop[i]);
        }
        if (!parent1.empty() && !parent2.empty()) break;
    }
    
    // Garante que temos pelo menos um pai
    if (parent1.empty() && !fit_pop.empty()) {
        parent1 = std::get<0>(fit_pop[0]);
    }
    if (parent2.empty() && !fit_pop.empty()) {
        parent2 = std::get<0>(fit_pop[0]);
    }
    
    return std::make_tuple(parent1, parent2);
}

// Crossover corrigido
std::tuple<std::vector<Item>, std::vector<Item>> 
crossover(std::tuple<std::vector<Item>, std::vector<Item>>& parents) {
    
    std::vector<Item>& p1 = std::get<0>(parents);
    std::vector<Item>& p2 = std::get<1>(parents);
    
    if (p1.empty() || p2.empty()) {
        return parents;
    }
    
    // Ponto de corte aleatório
    size_t cut1 = rand() % p1.size();
    size_t cut2 = rand() % p2.size();
    
    std::vector<Item> child1, child2;
    
    // Child1: primeira parte de p1 + segunda parte de p2
    child1.insert(child1.end(), p1.begin(), p1.begin() + cut1);
    child1.insert(child1.end(), p2.begin() + cut2, p2.end());
    
    // Child2: primeira parte de p2 + segunda parte de p1
    child2.insert(child2.end(), p2.begin(), p2.begin() + cut2);
    child2.insert(child2.end(), p1.begin() + cut1, p1.end());
        
    return std::make_tuple(child1, child2);
}

// Mutação corrigida
std::tuple<std::vector<Item>, std::vector<Item>> 
mutation(std::tuple<std::vector<Item>, std::vector<Item>>& children, float rate) {
    
    std::vector<Item> child1 = std::get<0>(children);
    std::vector<Item> child2 = std::get<1>(children);
    
    auto mutate_individual = [&](std::vector<Item>& individual) {
        if (individual.empty() || FLAGS.empty()) return;
        
        for (size_t i = 0; i < individual.size(); i++) {
            if ((double)rand() / RAND_MAX < rate) {
                int operation = rand() % 3;
                
                switch (operation) {
                    case 0: // Substituir
                        individual[i] = random_item(FLAGS);
                        break;
                        
                    case 1: // Remover (se tiver mais de 1 item)
                        if (individual.size() > 1) {
                            individual.erase(individual.begin() + i);
                            i--;
                        }
                        break;
                        
                    case 2: // Inserir
                        individual.insert(individual.begin() + i + 1, random_item(FLAGS));
                        i++;
                        break;
                }
            }
        }
        
        // Garante que não está vazio
        if (individual.empty()) {
            individual.push_back(random_item(FLAGS));
        }
    };
    
    mutate_individual(child1);
    mutate_individual(child2);
    
    return std::make_tuple(child1, child2);
}

// Avalia população
std::vector<std::tuple<std::vector<Item>, double>> 
fit_population(const std::vector<std::vector<Item>>& population, const std::string& file) {
    
    std::vector<std::tuple<std::vector<Item>, double>> fit_pop;
    fit_pop.reserve(population.size());
    
    for (const auto& individual : population) {
        double score = fitness(individual, file);
        fit_pop.emplace_back(individual, score);
    }
    
    return fit_pop;
}

std::vector<std::tuple<std::vector<Item>, double>> survivors(
        std::vector<std::tuple<std::vector<Item>, double>>& fit_pop,
        std::vector<std::tuple<std::vector<Item>, double>>& chil_pop) {
    
    int size_pop = fit_pop.size();
    
    // Combina pais e filhos
    std::vector<std::tuple<std::vector<Item>, double>> all_individuals;
    all_individuals.reserve(fit_pop.size() + chil_pop.size());
    all_individuals.insert(all_individuals.end(), fit_pop.begin(), fit_pop.end());
    all_individuals.insert(all_individuals.end(), chil_pop.begin(), chil_pop.end());
    
    // Se não temos indivíduos suficientes, retorna os que temos
    if (all_individuals.size() <= size_pop) {
        return all_individuals;
    }
    
    // Prepara dados para roleta ponderada
    std::vector<double> weights;
    std::vector<const std::tuple<std::vector<Item>, double>*> candidates;
    
    for (const auto& ind : all_individuals) {
        double fitness_val = std::get<1>(ind);
        
        // Tratamento de valores inválidos
        if (fitness_val == 0.0) {
            // Atribui um peso muito baixo para valores inválidos
            weights.push_back(0.01);
        } else {
            // Inverte o fitness: menor tempo (melhor) = maior peso
            // Adiciona um pequeno epsilon para evitar divisão por zero
            weights.push_back(1.0 / (fitness_val + 0.0001));
        }
        candidates.push_back(&ind);
    }
    
    // Normaliza os pesos para probabilidades
    double total_weight = 0.0;
    for (double w : weights) {
        total_weight += w;
    }
    
    std::vector<double> probabilities;
    for (double w : weights) {
        probabilities.push_back(w / total_weight);
    }
    
    // Cria distribuição acumulada para roleta
    std::vector<double> cumulative_probs;
    double cumulative = 0.0;
    for (double p : probabilities) {
        cumulative += p;
        cumulative_probs.push_back(cumulative);
    }
    
    // Garante que o último valor seja exatamente 1.0 (devido a erros de ponto flutuante)
    if (!cumulative_probs.empty()) {
        cumulative_probs.back() = 1.0;
    }
    
    // Seleção por roleta
    std::vector<std::tuple<std::vector<Item>, double>> new_population;
    new_population.reserve(size_pop);
    
    // Adiciona o melhor indivíduo garantido (elitismo simples)
    auto best_iter = std::min_element(all_individuals.begin(), all_individuals.end(),
        [](const auto& a, const auto& b) {
            double fit_a = std::get<1>(a);
            double fit_b = std::get<1>(b);
            
            if (fit_a == 0.0) return false;
            if (fit_b == 0.0) return true;
            return fit_a < fit_b;
        });
    
    if (best_iter != all_individuals.end() && std::get<1>(*best_iter) > 0.0) {
        new_population.push_back(*best_iter);
        
        // Remove o melhor da lista de candidatos para evitar duplicata
        auto it = std::find(candidates.begin(), candidates.end(), &(*best_iter));
        if (it != candidates.end()) {
            size_t index = it - candidates.begin();
            candidates.erase(candidates.begin() + index);
            cumulative_probs.erase(cumulative_probs.begin() + index);
        }
    }
    
    // Seleciona o restante por roleta
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_real_distribution<> dis(0.0, 1.0);
    
    while (new_population.size() < size_pop && !candidates.empty()) {
        double r = dis(gen);
        
        // Encontra o indivíduo selecionado pela roleta
        size_t selected = 0;
        for (size_t i = 0; i < cumulative_probs.size(); i++) {
            if (r <= cumulative_probs[i]) {
                selected = i;
                break;
            }
        }
        
        if (selected < candidates.size()) {
            new_population.push_back(*(candidates[selected]));
            
            // Remove o selecionado da lista de candidatos
            candidates.erase(candidates.begin() + selected);
            cumulative_probs.erase(cumulative_probs.begin() + selected);
            
            // Recalcula as probabilidades acumuladas
            if (!candidates.empty()) {
                // Recalcula pesos totais
                total_weight = 0.0;
                for (size_t i = 0; i < candidates.size(); i++) {
                    const auto& ind = *(candidates[i]);
                    double fitness_val = std::get<1>(ind);
                    if (fitness_val == 0.0) {
                        weights[i] = 0.01;
                    } else {
                        weights[i] = 1.0 / (fitness_val + 0.0001);
                    }
                    total_weight += weights[i];
                }
                
                // Recalcula probabilidades acumuladas
                cumulative = 0.0;
                for (size_t i = 0; i < weights.size(); i++) {
                    double prob = weights[i] / total_weight;
                    cumulative += prob;
                    cumulative_probs[i] = cumulative;
                }
                
                if (!cumulative_probs.empty()) {
                    cumulative_probs.back() = 1.0;
                }
            }
        }
    }
    
    // Se por algum motivo não temos indivíduos suficientes, completa com aleatórios
    if (new_population.size() < size_pop) {
        int needed = size_pop - new_population.size();
        for (int i = 0; i < needed && i < (int)all_individuals.size(); i++) {
            new_population.push_back(all_individuals[i]);
        }
    }
    
    return new_population;
}

// Função principal do algoritmo evolutivo
void runEvolutionaryProgramming(const std::string& file, int max_generations_without_improvement) {
    
    // Inicializa random seed
    srand(time(nullptr));
    
    int no_improvement_count = 0;
    int generation = 0;
    
    // Gera população inicial
    std::cout << "Gerando população inicial..." << std::endl;
    std::vector<std::vector<Item>> population = initiation_population();
    
    // Avalia população inicial
    std::cout << "Avaliando população inicial..." << std::endl;
    auto fit_pop = fit_population(population, file);
    
    auto global_best = find_best(fit_pop);
    std::cout << "Melhor inicial: " << std::get<1>(global_best) << " segundos" << std::endl;
    
    while (no_improvement_count < max_generations_without_improvement) {
        generation++;
        std::cout << "\n--------------------------------------------------" << std::endl;
        std::cout << "Geração: " << generation << std::endl;
        std::cout << "Sem melhoria há: " << no_improvement_count << " gerações" << std::endl;
        
        std::vector<std::tuple<std::vector<Item>, double>> child_pop;
        child_pop.reserve(fit_pop.size());
        
        // Gera filhos
        for (size_t i = 0; i < fit_pop.size() / 2; i++) {
            // Seleciona pais
            auto parents = select(fit_pop);
            
            // Crossover
            auto children = crossover(parents);
            
            // Mutação
            children = mutation(children, 0.1);
            
            // Avalia filhos
            double fit1 = fitness(std::get<0>(children), file);
            double fit2 = fitness(std::get<1>(children), file);
            
            child_pop.emplace_back(std::get<0>(children), fit1);
            child_pop.emplace_back(std::get<1>(children), fit2);
        }
        
        // Seleção de sobreviventes (elitismo simples)
        std::vector<std::tuple<std::vector<Item>, double>> new_pop;
        
        // Mantém o melhor da geração anterior
        new_pop.push_back(global_best);
        
        // Adiciona os melhores filhos
        auto best_child = find_best(child_pop);
        new_pop.push_back(best_child);
        
        // Completa com os melhores entre pais e filhos
        std::vector<std::tuple<std::vector<Item>, double>> all_individuals;
        all_individuals.insert(all_individuals.end(), fit_pop.begin(), fit_pop.end());
        all_individuals.insert(all_individuals.end(), child_pop.begin(), child_pop.end());
        
        // Ordena por fitness (menor é melhor)
        std::sort(all_individuals.begin(), all_individuals.end(),
            [](const auto& a, const auto& b) {
                double fit_a = std::get<1>(a);
                double fit_b = std::get<1>(b);
                
                // Trata valores inválidos
                if (fit_a == 0.0) return false;
                if (fit_b == 0.0) return true;
                
                return fit_a < fit_b;
            });
        
        // Adiciona os melhores até completar a população
        for (const auto& ind : all_individuals) {
            if (new_pop.size() >= fit_pop.size()) break;
            
            // Evita duplicados
            bool is_duplicate = false;
            std::string ind_str = itemsToFlagString(std::get<0>(ind));
            
            for (const auto& existing : new_pop) {
                if (itemsToFlagString(std::get<0>(existing)) == ind_str) {
                    is_duplicate = true;
                    break;
                }
            }
            
            if (!is_duplicate && std::get<1>(ind) > 0.0) {
                new_pop.push_back(ind);
            }
        }
        
        fit_pop = survivors(fit_pop, child_pop);
        
        // Atualiza o melhor global
        auto local_best = find_best(fit_pop);

        if (std::get<1>(local_best) > 0.0 && 
            std::get<1>(local_best) < std::get<1>(global_best)) {
            
            global_best = local_best;
            std::cout << "Novo melhor: " << std::get<1>(global_best) << " segundos" << std::endl;
            std::cout << "Flags: " << itemsToFlagString(std::get<0>(global_best)) << std::endl;
            no_improvement_count = 0;
        } else {
            no_improvement_count++;
        }
        
        // Limpa memória periodicamente
        if (generation % 10 == 0) {
            clearUtilFolder();
        }
    }
    
    std::cout << "\n==================================================" << std::endl;
    std::cout << "Melhor solução encontrada: " << std::get<1>(global_best) << " segundos" << std::endl;
    std::cout << "Flags: " << itemsToFlagString(std::get<0>(global_best)) << std::endl;
    std::cout << "Total de gerações: " << generation << std::endl;
}

// Função para extrair tempo do arquivo do perf
double getTime(const std::string& file) {
    std::ifstream f(file);
    std::string line;
    
    while (std::getline(f, line)) {
        if (line.find("seconds time elapsed") != std::string::npos) {
            std::stringstream ss(line);
            std::string time;
            ss >> time;
            
            // Converte vírgula para ponto
            for (char& c : time) {
                if (c == ',') c = '.';
            }
            
            try {
                return std::stod(time);
            } catch (...) {
                return 0.0;
            }
        }
    }
    return 0.0;
}

// Função principal que testa -O1, -O2 e -O3
std::tuple<double, double, double> testOptimizations(const std::string& file) {
    double o1 = 0.0, o2 = 0.0, o3 = 0.0;
    
    // Testa cada nível de otimização
    std::string levels[] = {"O1", "O2", "O3"};
    double* results[] = {&o1, &o2, &o3};
    
    for (int i = 0; i < 3; i++) {
        clearUtilFolder();
        
        // 1. Compilar com a otimização
        std::string cmd = "clang -" + levels[i] + " " + file + ".bc -o util/exec";
        if (system(cmd.c_str()) != 0) {
            *results[i] = 0.0;
            continue;
        }
        
        // 2. Executar com perf
        std::string perf = "perf stat -o util/time.txt util/exec 2>&1";
        system(perf.c_str());
        
        // 3. Extrair tempo
        *results[i] = getTime("util/time.txt");
        
        // 4. Limpar arquivos
        fs::remove("util/exec");
        fs::remove("util/time.txt");
    }
    
    return std::make_tuple(o1, o2, o3);
}
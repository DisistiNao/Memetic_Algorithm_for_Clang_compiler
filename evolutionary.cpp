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

std::vector<Item> FLAGS;

std::mt19937 eRng(std::random_device{}());

std::vector<std::vector<Item>> initiation_population(int n = 10);
double fitness(const std::vector<Item>& individual, const std::string& file);
std::vector<std::tuple<std::vector<Item>, double>> fit_population(const std::vector<std::vector<Item>>& population, const std::string& file);
std::tuple<std::vector<Item>, std::vector<Item>> select(const std::vector<std::tuple<std::vector<Item>, double>>& fit_pop);
std::tuple<std::vector<Item>, double> find_best(const std::vector<std::tuple<std::vector<Item>, double>>& fit_pop);
std::tuple<std::vector<Item>, std::vector<Item>> crossover(std::tuple<std::vector<Item>, std::vector<Item>>& chil);
std::tuple<std::vector<Item>, std::vector<Item>> mutation(std::tuple<std::vector<Item>, std::vector<Item>>& chil, float rate = 0.05);
std::tuple<std::vector<Item>, std::vector<Item>> random_descent(std::tuple<std::vector<Item>, std::vector<Item>>& chil, const std::string& file);
std::vector<std::tuple<std::vector<Item>, double>> survivors(std::vector<std::tuple<std::vector<Item>, double>>& fit_pop, std::vector<std::tuple<std::vector<Item>, double>>& chil_pop);
std::vector<Item> randomImprovement(std::vector<Item> children, std::string file, int max_iteration = 25, double run_rate = 0.05);
std::vector<std::vector<Item>> grasp_initiation_population(const std::string& file, int n = 10);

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

bool validate_flags(const std::vector<Item>& flags) {
    if (flags.empty()) return false;
    
    std::string flag_str = itemsToFlagString(flags);
    
    if (flag_str.find("inline<only-mandatory>") != std::string::npos ||
        flag_str.find("wholeprogramdevirt") != std::string::npos) {
        return false;
    }
    
    return true;
}

double fitness(const std::vector<Item>& individual, const std::string& file) {
    if (!validate_flags(individual)) {
        return 0.0;
    }
    
    std::string bcOut = "util/output.bc";
    std::string execOut = "util/output";
    std::string txtOut = "util/output.txt";
    
    clearUtilFolder();
    
    std::string flagsStr = itemsToFlagString(individual);
    
    std::string test_cmd = "opt --help-list 2>&1 | grep -q 'passes'";
    if (system(test_cmd.c_str()) != 0) {
        std::cerr << "Erro: opt não encontrado ou não suporta --passes" << std::endl;
        return 0.0;
    }
    
    std::string cmd = "opt --passes=\"" + flagsStr + "\" " + file + ".bc -o " + bcOut + " 2>&1";
    std::string opt_output = exec_command(cmd);
    
    if (!opt_output.empty() && (opt_output.find("error") != std::string::npos || 
                                opt_output.find("invalid") != std::string::npos ||
                                opt_output.find("unknown") != std::string::npos)) {
        std::cerr << "Erro no opt: " << opt_output.substr(0, 100) << std::endl;
        clearUtilFolder();
        return 0.0;
    }
    
    if (!fs::exists(bcOut)) {
        std::cerr << "Erro: arquivo .bc não foi criado" << std::endl;
        clearUtilFolder();
        return 0.0;
    }
    
    std::string clang_cmd = "clang " + bcOut + " -o " + execOut + " 2>&1";
    std::string clang_output = exec_command(clang_cmd);
    
    if (!clang_output.empty() && clang_output.find("error") != std::string::npos) {
        std::cerr << "Erro no clang: " << clang_output.substr(0, 100) << std::endl;
        clearUtilFolder();
        return 0.0;
    }
    
    std::string perf_cmd = "perf stat -o " + txtOut + " " + execOut + " 2>&1";
    if (system(perf_cmd.c_str()) != 0) {
        std::cerr << "Erro no perf ou na execução" << std::endl;
    }
    
    std::ifstream result_file(txtOut);
    std::string line;
    double time_value = 0.0;
    
    if (result_file.is_open()) {
        while (std::getline(result_file, line)) {
            if (line.find("seconds time elapsed") != std::string::npos) {
                std::istringstream iss(line);
                std::string time_str;
                iss >> time_str;
                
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
    
    clearUtilFolder();
    
    return time_value;
}
// /*
std::vector<Item> generateGraspFlags(const std::string& file, int size_list = 20) {
    std::uniform_int_distribution<> sizeDist(3, 50);
    int count = sizeDist(eRng);

    std::vector<Item> best;

    for(int i = 0; i < count; i++) {
        std::vector<std::tuple<std::vector<Item>, double>> list_local;
        list_local.resize(size_list);  // agora os índices existem

        // Inicializa com best
        for (int j = 0; j < size_list; j++) {
            std::get<0>(list_local[j]) = best;
        }

        // Preenche e calcula fitness
        for(int j = 0; j < size_list; j++) {
            std::get<0>(list_local[j]).push_back(random_item(FLAGS));
            std::get<1>(list_local[j]) = fitness(std::get<0>(list_local[j]), file);
        }

        // select() permanece intocado
        auto new_best = select(list_local);

        // GRASP usa apenas o primeiro pai
        best = std::get<0>(new_best);
    }

    return best;
}

std::vector<std::vector<Item>> grasp_initiation_population(const std::string& file, int n) {
    std::vector<std::vector<Item>> population;
    population.reserve(n);

    int attempts = 0;
    while (population.size() < (size_t)n && attempts < n * 10) {
        std::vector<Item> candidate = generateGraspFlags(file);

        if (validate_flags(candidate)) {
            population.push_back(candidate);
        }
        attempts++;
    }

    if (population.empty()) {
        std::vector<Item> minimal_flags;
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
// */
std::vector<std::vector<Item>> initiation_population(int n) {
    std::vector<std::vector<Item>> population;
    population.reserve(n);
    
    int attempts = 0;
    while (population.size() < (size_t)n && attempts < n * 10) {
        std::vector<Item> candidate = generateRandomFlags(FLAGS);
        
        if (validate_flags(candidate)) {
            population.push_back(candidate);
        }
        attempts++;
    }
    
    if (population.empty()) {
        std::vector<Item> minimal_flags;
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

std::tuple<std::vector<Item>, std::vector<Item>> 
select(const std::vector<std::tuple<std::vector<Item>, double>>& fit_pop) {
    
    if (fit_pop.empty()) {
        return std::make_tuple(std::vector<Item>(), std::vector<Item>());
    }
    
    double worst = find_worst(fit_pop);
    if (worst == 0.0) worst = 1.0;
    
    std::vector<double> adjusted_fitness;
    double total_adjusted = 0.0;
    
    for (const auto& item : fit_pop) {
        double value = std::get<1>(item);
        if (value == 0.0) value = worst * 2;
        double adjusted = worst / value;
        adjusted_fitness.push_back(adjusted);
        total_adjusted += adjusted;
    }
    
    std::vector<double> probabilities;
    double cumulative = 0.0;
    
    for (double adj : adjusted_fitness) {
        cumulative += adj / total_adjusted;
        probabilities.push_back(cumulative);
    }
    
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
    
    if (parent1.empty() && !fit_pop.empty()) {
        parent1 = std::get<0>(fit_pop[0]);
    }
    if (parent2.empty() && !fit_pop.empty()) {
        parent2 = std::get<0>(fit_pop[0]);
    }
    
    return std::make_tuple(parent1, parent2);
}

std::tuple<std::vector<Item>, std::vector<Item>> 
crossover(std::tuple<std::vector<Item>, std::vector<Item>>& parents) {
    
    std::vector<Item>& p1 = std::get<0>(parents);
    std::vector<Item>& p2 = std::get<1>(parents);
    
    if (p1.empty() || p2.empty()) {
        return parents;
    }
    
    size_t cut1 = rand() % p1.size();
    size_t cut2 = rand() % p2.size();
    
    std::vector<Item> child1, child2;
    
    child1.insert(child1.end(), p1.begin(), p1.begin() + cut1);
    child1.insert(child1.end(), p2.begin() + cut2, p2.end());
    
    child2.insert(child2.end(), p2.begin(), p2.begin() + cut2);
    child2.insert(child2.end(), p1.begin() + cut1, p1.end());
        
    return std::make_tuple(child1, child2);
}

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
                    case 0:
                        individual[i] = random_item(FLAGS);
                        break;
                        
                    case 1:
                        if (individual.size() > 1) {
                            individual.erase(individual.begin() + i);
                            i--;
                        }
                        break;
                        
                    case 2:
                        individual.insert(individual.begin() + i + 1, random_item(FLAGS));
                        i++;
                        break;
                }
            }
        }
        
        if (individual.empty()) {
            individual.push_back(random_item(FLAGS));
        }
    };
    
    mutate_individual(child1);
    mutate_individual(child2);
    
    return std::make_tuple(child1, child2);
}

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
    
    std::vector<std::tuple<std::vector<Item>, double>> all_individuals;
    all_individuals.reserve(fit_pop.size() + chil_pop.size());
    all_individuals.insert(all_individuals.end(), fit_pop.begin(), fit_pop.end());
    all_individuals.insert(all_individuals.end(), chil_pop.begin(), chil_pop.end());
    
    if (all_individuals.size() <= size_pop) {
        return all_individuals;
    }
    
    std::vector<double> weights;
    std::vector<const std::tuple<std::vector<Item>, double>*> candidates;
    
    for (const auto& ind : all_individuals) {
        double fitness_val = std::get<1>(ind);
        
        if (fitness_val == 0.0) {
            weights.push_back(0.01);
        } else {
            weights.push_back(1.0 / (fitness_val + 0.0001));
        }
        candidates.push_back(&ind);
    }
    
    double total_weight = 0.0;
    for (double w : weights) {
        total_weight += w;
    }
    
    std::vector<double> probabilities;
    for (double w : weights) {
        probabilities.push_back(w / total_weight);
    }
    
    std::vector<double> cumulative_probs;
    double cumulative = 0.0;
    for (double p : probabilities) {
        cumulative += p;
        cumulative_probs.push_back(cumulative);
    }
    
    if (!cumulative_probs.empty()) {
        cumulative_probs.back() = 1.0;
    }
    
    std::vector<std::tuple<std::vector<Item>, double>> new_population;
    new_population.reserve(size_pop);
    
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
        
        auto it = std::find(candidates.begin(), candidates.end(), &(*best_iter));
        if (it != candidates.end()) {
            size_t index = it - candidates.begin();
            candidates.erase(candidates.begin() + index);
            cumulative_probs.erase(cumulative_probs.begin() + index);
        }
    }
    
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_real_distribution<> dis(0.0, 1.0);
    
    while (new_population.size() < size_pop && !candidates.empty()) {
        double r = dis(gen);
        
        size_t selected = 0;
        for (size_t i = 0; i < cumulative_probs.size(); i++) {
            if (r <= cumulative_probs[i]) {
                selected = i;
                break;
            }
        }
        
        if (selected < candidates.size()) {
            new_population.push_back(*(candidates[selected]));
            
            candidates.erase(candidates.begin() + selected);
            cumulative_probs.erase(cumulative_probs.begin() + selected);
            
            if (!candidates.empty()) {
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
    
    if (new_population.size() < size_pop) {
        int needed = size_pop - new_population.size();
        for (int i = 0; i < needed && i < (int)all_individuals.size(); i++) {
            new_population.push_back(all_individuals[i]);
        }
    }
    
    return new_population;
}

std::vector<Item> 
randomImprovement(std::vector<Item> children, std::string file, int max_iteration, double run_rate) {
    std::uniform_real_distribution<double> unif(0.0, 1.0);

    if (unif(eRng) >= run_rate)
        return children;

    std::vector<Item> best = children;
    double best_fit = fitness(best, file);

    std::vector<Item> ind = children;
    int ind_size = ind.size();

    for (int i = 0; i < max_iteration; i++) {

        int operation = eRng() % 3;
        int pos = eRng() % ind_size;

        switch (operation) {
            case 0:
                ind[pos] = random_item(FLAGS);
                break;

            case 1:
                if (ind_size > 1) {
                    ind.erase(ind.begin() + pos);
                    ind_size--;
                }
                break;

            case 2:
                if (pos == ind_size - 1)
                    ind.push_back(random_item(FLAGS));
                else
                    ind.insert(ind.begin() + pos, random_item(FLAGS));

                ind_size++;
                break;
        }

        double f = fitness(ind, file);

        if (f < best_fit) {
            best = ind;
            best_fit = f;
        } else {
            ind = best;
            ind_size = ind.size();
        }
    }

    return best;
}

std::tuple<std::vector<Item>, double> runEvolutionaryProgramming(const std::string& file, int max_generations_without_improvement) {
    srand(time(nullptr));
    
    int no_improvement_count = 0;
    int generation = 0;
    
    std::cout << "Gerando população inicial..." << std::endl;
    std::vector<std::vector<Item>> population = initiation_population(7);
    auto grasp_pop = grasp_initiation_population(file, 3);
    population.insert(population.end(), grasp_pop.begin(), grasp_pop.end());

    std::cout << "\n--------------------------------------------------" << std::endl;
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
        
        for (size_t i = 0; i < fit_pop.size() / 2; i++) {
            auto parents = select(fit_pop);
            
            auto children = crossover(parents);
            
            children = mutation(children, 0.1);
            
            std::get<0>(children) = randomImprovement(std::get<0>(children), file);
            std::get<1>(children) = randomImprovement(std::get<1>(children), file);

            double fit1 = fitness(std::get<0>(children), file);
            double fit2 = fitness(std::get<1>(children), file);
            
            child_pop.emplace_back(std::get<0>(children), fit1);
            child_pop.emplace_back(std::get<1>(children), fit2);
        }
        
        std::vector<std::tuple<std::vector<Item>, double>> new_pop;
        
        new_pop.push_back(global_best);
        
        auto best_child = find_best(child_pop);
        new_pop.push_back(best_child);
        
        std::vector<std::tuple<std::vector<Item>, double>> all_individuals;
        all_individuals.insert(all_individuals.end(), fit_pop.begin(), fit_pop.end());
        all_individuals.insert(all_individuals.end(), child_pop.begin(), child_pop.end());
        
        std::sort(all_individuals.begin(), all_individuals.end(),
            [](const auto& a, const auto& b) {
                double fit_a = std::get<1>(a);
                double fit_b = std::get<1>(b);
                
                if (fit_a == 0.0) return false;
                if (fit_b == 0.0) return true;
                
                return fit_a < fit_b;
            });
        
        for (const auto& ind : all_individuals) {
            if (new_pop.size() >= fit_pop.size()) break;
            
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
        
        if (generation % 10 == 0) {
            clearUtilFolder();
        }
    }
    
    std::cout << "\n==================================================" << std::endl;
    std::cout << "Melhor solução encontrada: " << std::get<1>(global_best) << " segundos" << std::endl;
    std::cout << "Flags: " << itemsToFlagString(std::get<0>(global_best)) << std::endl;
    std::cout << "Total de gerações: " << generation << std::endl;

    return global_best;
}

double getTime(const std::string& file) {
    std::ifstream f(file);
    std::string line;
    
    while (std::getline(f, line)) {
        if (line.find("seconds time elapsed") != std::string::npos) {
            std::stringstream ss(line);
            std::string time;
            ss >> time;
            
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

std::tuple<double, double, double> testOptimizations(const std::string& file) {
    double o1 = 0.0, o2 = 0.0, o3 = 0.0;
    
    std::string levels[] = {"O1", "O2", "O3"};
    double* results[] = {&o1, &o2, &o3};
    
    for (int i = 0; i < 3; i++) {
        clearUtilFolder();
        
        std::string cmd = "clang -" + levels[i] + " " + file + ".bc -o util/exec";
        if (system(cmd.c_str()) != 0) {
            *results[i] = 0.0;
            continue;
        }
        
        std::string perf = "perf stat -o util/time.txt util/exec 2>&1";
        system(perf.c_str());
        
        *results[i] = getTime("util/time.txt");
        
        fs::remove("util/exec");
        fs::remove("util/time.txt");
    }
    
    return std::make_tuple(o1, o2, o3);
}
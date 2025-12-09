#include <random>
#include <tuple>
#include <vector>
#include <iostream>
#include <fstream>
#include <string>
#include <algorithm>
#include <sstream>
#include <set>
#include <vector>
#include <algorithm>
#include "json.hpp"
#include <filesystem>
#include <map>

using json = nlohmann::json;

namespace fs = std::filesystem;

void genBC() {
    for(int i = 1; i < 10; i++) {
        std::string cmd = "clang -O0 -c -emit-llvm input/000";
        cmd += std::to_string(i) + ".c -o bc/000" + std::to_string(i) + ".bc";
        system(cmd.c_str());
    }
}

void genOptimizationsLists() {
    for(int i = 1; i < 9; i++) {
        std::string o1 = "opt --passes='default<O1>' --print-pipeline-passes bc/000";
        o1 += std::to_string(i) + ".bc > o1/000" + std::to_string(i) + ".txt";
        system(o1.c_str());

        std::string o2 = "opt --passes='default<O2>' --print-pipeline-passes bc/000";
        o2 += std::to_string(i) + ".bc > o2/000" + std::to_string(i) + ".txt";
        system(o2.c_str());

        std::string o3 = "opt --passes='default<O3>' --print-pipeline-passes bc/000";
        o3 += std::to_string(i) + ".bc > o3/000" + std::to_string(i) + ".txt";
        system(o3.c_str());
    }
}

struct Node {
    std::string name;                // nome base
    std::vector<Node> angleArgs;     // argumentos dentro de <...> (se houver)
    std::vector<Node> parenArgs;     // argumentos dentro de (...) (se houver)
    bool hasAngle = false;
    bool hasParen = false;
};

// Trim simples
static std::string trim(const std::string &s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

// Parser recursivo
class Parser {
public:
    Parser(const std::string &input): s(input), i(0), n(input.size()) {}

    // Parse uma lista de expressões separadas por vírgula ao nível corrente
    std::vector<Node> parseTopLevelList() {
        std::vector<Node> out;
        skipSpaces();
        while (i < n) {
            Node node = parseExpression();
            if (!node.name.empty() || node.hasAngle || node.hasParen) {
                out.push_back(std::move(node));
            }
            skipSpaces();
            if (i < n && s[i] == ',') { ++i; skipSpaces(); continue; }
            else break;
        }
        return out;
    }

private:
    const std::string s;
    size_t i;
    size_t n;

    void skipSpaces() {
        while (i < n && isspace((unsigned char)s[i])) ++i;
    }

    // Parse um nome (até encontrar delimiting char)
    std::string parseName() {
        skipSpaces();
        size_t start = i;
        while (i < n) {
            char c = s[i];
            if (c == '<' || c == '(' || c == ')' || c == '>' || c == ',' || c == ';') break;
            // allow almost any char in name except delimiters and spaces
            ++i;
        }
        std::string name = s.substr(start, i - start);
        return trim(name);
    }

    // Parse uma expressão: name [<...>] [(...)] (ordem: name, possivelmente <>, possivelmente ())
    Node parseExpression() {
        skipSpaces();
        Node node;
        node.name = parseName();
        skipSpaces();
        // Pode haver <> ou () ou ambos (em qualquer ordem no input é raro; usualmente <> antes de ())
        // Tratamos se vier '<'
        if (i < n && s[i] == '<') {
            node.hasAngle = true;
            ++i; // consumir '<'
            node.angleArgs = parseListUntil('>',';'); // separar por ';'
            if (i < n && s[i] == '>') ++i; // consumir '>'
            skipSpaces();
        }
        if (i < n && s[i] == '(') {
            node.hasParen = true;
            ++i; // consumir '('
            node.parenArgs = parseListUntil(')', ','); // separar por ','
            if (i < n && s[i] == ')') ++i; // consumir ')'
            skipSpaces();
        }
        return node;
    }

    // parse list de expressões até encountering endChar.
    // splitChar é o separador entre itens (',' para parens, ';' para angles).
    std::vector<Node> parseListUntil(char endChar, char splitChar) {
        std::vector<Node> items;
        skipSpaces();
        // Handle empty list immediately
        if (i < n && s[i] == endChar) {
            return items; // vazio
        }
        while (i < n) {
            // Parse one item: it can be a nested expression (name[<..>][(...)]) or a simple token.
            // We'll parse using parseExpression but stop at splitChar or endChar (parseExpression is aware of delimiters).
            Node item = parseExpressionInList(splitChar, endChar);
            if (!item.name.empty() || item.hasAngle || item.hasParen) {
                items.push_back(std::move(item));
            }
            skipSpaces();
            if (i < n && s[i] == splitChar) {
                ++i; // consumir separador
                skipSpaces();
                continue;
            } else break;
        }
        return items;
    }

    // parse expression quando estamos dentro de lista; precisa parar corretamente ao encontrar separadores.
    Node parseExpressionInList(char splitChar, char endChar) {
        skipSpaces();
        Node node;
        // Nome pode conter '=' e números etc, então parseName() funciona.
        node.name = parseName();
        skipSpaces();
        // Se encontrar '<' ou '(' continue recursivamente
        if (i < n && s[i] == '<') {
            node.hasAngle = true;
            ++i;
            node.angleArgs = parseListUntil('>', ';');
            if (i < n && s[i] == '>') ++i;
            skipSpaces();
        }
        if (i < n && s[i] == '(') {
            node.hasParen = true;
            ++i;
            node.parenArgs = parseListUntil(')', ',');
            if (i < n && s[i] == ')') ++i;
            skipSpaces();
        }
        return node;
    }
};

// Converte Node -> várias entradas (pois um Node com <> e () produz duas chaves distintas)
void collectEntriesFromNode(const Node &node, std::vector<std::pair<std::string, json>> &out) {
    // helper para converter Node para json value (string ou object) recursivamente
    auto nodeToJsonValue = [&](auto&& self, const Node &nd) -> json {
        // se não tem <> e não tem (), é apenas string (nome)
        if (!nd.hasAngle && !nd.hasParen) {
            return json(nd.name);
        }
        // caso tenha só angle ou só paren ou ambos, representamos os filhos como arrays;
        // mas para valores dentro do array, usamos a representação recursiva:
        // - se filho simples -> string
        // - se filho composto -> objeto(s) (mas como array element, convertemos a node filho em objeto(s))
        // Aqui retornamos um object only if node itself must be represented as object in-place.
        // However we'll not embed complex object here; this function returns either string or object mapping single key->array
        json result = json::object();
        // if nd.hasAngle -> create "name<>": [...]
        if (nd.hasAngle) {
            json arr = json::array();
            for (const auto &child : nd.angleArgs) {
                // if child is simple -> string, else if complex -> object(s)
                if (!child.hasAngle && !child.hasParen) {
                    arr.push_back(child.name);
                } else {
                    // child can produce one or two objects (child has <> and/or ())
                    // For nested representation inside an array element we will:
                    // - if child.hasAngle -> push object "childName<>": [...]
                    if (child.hasAngle) {
                        json subArr = json::array();
                        for (const auto &g : child.angleArgs) {
                            if (!g.hasAngle && !g.hasParen) subArr.push_back(g.name);
                            else subArr.push_back(self(self, g)); // recursive nested complex -> object
                        }
                        json obj; obj[ child.name + "<>" ] = subArr;
                        arr.push_back(obj);
                    }
                    // - if child.hasParen -> push object "childName()": [...]
                    if (child.hasParen) {
                        json subArr = json::array();
                        for (const auto &g : child.parenArgs) {
                            if (!g.hasAngle && !g.hasParen) subArr.push_back(g.name);
                            else subArr.push_back(self(self, g));
                        }
                        json obj; obj[ child.name + "()" ] = subArr;
                        arr.push_back(obj);
                    }
                }
            }
            result[ nd.name + "<>" ] = arr;
        }
        // if nd.hasParen -> create "name()": [...]
        if (nd.hasParen) {
            json arr = json::array();
            for (const auto &child : nd.parenArgs) {
                if (!child.hasAngle && !child.hasParen) {
                    arr.push_back(child.name);
                } else {
                    if (child.hasAngle) {
                        json subArr = json::array();
                        for (const auto &g : child.angleArgs) {
                            if (!g.hasAngle && !g.hasParen) subArr.push_back(g.name);
                            else subArr.push_back(self(self, g));
                        }
                        json obj; obj[ child.name + "<>" ] = subArr;
                        arr.push_back(obj);
                    }
                    if (child.hasParen) {
                        json subArr = json::array();
                        for (const auto &g : child.parenArgs) {
                            if (!g.hasAngle && !g.hasParen) subArr.push_back(g.name);
                            else subArr.push_back(self(self, g));
                        }
                        json obj; obj[ child.name + "()" ] = subArr;
                        arr.push_back(obj);
                    }
                }
            }
            // se já tínhamos result (por angle) e nome igual com arr existia, então separamos: 
            // para facilitar a fusão posterior, retornamos uma pair; aqui adicionamos "name()"
            result[ nd.name + "()" ] = arr;
        }
        return result;
    };

    // Se nó simples -> adiciona nothing here (caller will treat simple separately)
    if (!node.hasAngle && !node.hasParen) {
        // nothing
        return;
    }

    // Se nó possui angle -> produce pair key -> value array (value may contain nested objects)
    if (node.hasAngle) {
        json arr = json::array();
        for (const auto &child : node.angleArgs) {
            if (!child.hasAngle && !child.hasParen) arr.push_back(child.name);
            else {
                // convert child to either object(s). nodeToJsonValue returns object that may include both keys;
                json v = nodeToJsonValue(nodeToJsonValue, child);
                // v may be object containing 1 or 2 keys; push that object (or each key separately)
                if (v.is_object() && v.size() > 0) {
                    // push each key-object separately for clarity
                    for (auto &it : v.items()) {
                        json obj; obj[it.key()] = it.value();
                        arr.push_back(obj);
                    }
                } else {
                    arr.push_back(v);
                }
            }
        }
        out.emplace_back(node.name + "<>", arr);
    }

    if (node.hasParen) {
        json arr = json::array();
        for (const auto &child : node.parenArgs) {
            if (!child.hasAngle && !child.hasParen) arr.push_back(child.name);
            else {
                json v = nodeToJsonValue(nodeToJsonValue, child);
                if (v.is_object() && v.size() > 0) {
                    for (auto &it : v.items()) {
                        json obj; obj[it.key()] = it.value();
                        arr.push_back(obj);
                    }
                } else {
                    arr.push_back(v);
                }
            }
        }
        out.emplace_back(node.name + "()", arr);
    }
}

// converte Node simples (sem <> e sem ()) para json value (string)
json nodeToSimpleJson(const Node &node) {
    return json(node.name);
}

// Le todo arquivo como string
std::string readAllFile(const std::string &path) {
    std::ifstream ifs(path);
    if (!ifs) return "";
    std::ostringstream ss;
    ss << ifs.rdbuf();
    return ss.str();
}

void getFlags(const std::string txtFile, const std::string jsonFile = "flags.json") {
    std::string data = readAllFile(txtFile);
    if (data.empty()) {
        std::cerr << "Erro ao abrir ou arquivo vazio: " << txtFile << "\n";
        return;
    }

    // Normalize: remover quebras de linha que não estejam entre tokens dificultando parser
    // (parser já tolera espaços)
    std::string input = data;
    // Remove eventual BOM
    if (!input.empty() && (unsigned char)input[0] == 0xEF) {
        if (input.size() >= 3 && (unsigned char)input[0] == 0xEF && (unsigned char)input[1] == 0xBB && (unsigned char)input[2] == 0xBF)
            input = input.substr(3);
    }

    Parser parser(input);
    std::vector<Node> nodes = parser.parseTopLevelList();

    // Carrega JSON existente
    json j;
    {
        std::ifstream jf(jsonFile);
        if (jf) {
            try {
                jf >> j;
            } catch (...) {
                // invalid json -> inicializar
                j = json::object();
            }
        } else {
            j = json::object();
        }
    }
    if (!j.contains("Flags")) j["Flags"] = json::array();

    // estrutura para evitar duplicações:
    std::set<std::string> simpleFlags;
    // functionMap: key -> set of serialized json values (usamos dump() para dedupe)
    std::map<std::string, std::set<std::string>> functionMap;

    // carregar existentes
    for (const auto &it : j["Flags"]) {
        if (it.is_string()) {
            simpleFlags.insert(it.get<std::string>());
        } else if (it.is_object()) {
            for (auto &p : it.items()) {
                json val = p.value();
                if (val.is_array()) {
                    for (const auto &elem : val) {
                        functionMap[p.key()].insert(elem.dump());
                    }
                }
            }
        }
    }

    // Processar nós novos
    for (const auto &nd : nodes) {
        if (!nd.hasAngle && !nd.hasParen) {
            // simples
            if (!nd.name.empty()) simpleFlags.insert(nd.name);
            continue;
        }
        // coletar as entradas (pode gerar 1 ou 2 pares)
        std::vector<std::pair<std::string, json>> entries;
        collectEntriesFromNode(nd, entries);

        for (const auto &kv : entries) {
            const std::string &key = kv.first;
            const json &val = kv.second;
            // val é array, seus elementos podem ser string ou object
            for (const auto &elem : val) {
                functionMap[key].insert(elem.dump());
            }
        }
    }

    // Recontrói Flags
    json outArr = json::array();
    // inserir simples (ordenamos para estabilidade)
    std::vector<std::string> svec(simpleFlags.begin(), simpleFlags.end());
    std::sort(svec.begin(), svec.end());
    for (const auto &s : svec) outArr.push_back(s);

    // inserir functionMap (ordenamos por key)
    std::vector<std::string> keys;
    for (const auto &p : functionMap) keys.push_back(p.first);
    std::sort(keys.begin(), keys.end());
    for (const auto &k : keys) {
        json arr = json::array();
        // Para manter ordem estável, colocamos elementos ordenados por sua representação textual
        std::vector<std::string> elems(functionMap[k].begin(), functionMap[k].end());
        std::sort(elems.begin(), elems.end());
        for (const auto &dumped : elems) {
            // cada dumped é um JSON textual; parse para json real
            try {
                json v = json::parse(dumped);
                arr.push_back(v);
            } catch (...) {
                // fallback: push as string
                arr.push_back(dumped);
            }
        }
        json obj;
        obj[k] = arr;
        outArr.push_back(obj);
    }

    j["Flags"] = outArr;

    // grava arquivo
    std::ofstream ofs(jsonFile);
    if (!ofs) {
        std::cerr << "Erro ao abrir para escrita: " << jsonFile << "\n";
        return;
    }
    ofs << j.dump(4) << "\n";
    ofs.close();

    std::cout << "flags.json atualizado com sucesso!\n";
}

int main() {
    std::vector<std::string> dirs = {"o1", "o2", "o3"};

    for (const auto& dirName : dirs) {
        for (const auto& entry : fs::directory_iterator(dirName)) {
            if (entry.is_regular_file() && entry.path().extension() == ".txt") {

                std::string inputPath = entry.path().string();
                getFlags(inputPath);
            }
        }
    }

    return 0;
}
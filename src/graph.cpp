#include "graph.hpp"
#include <fstream>
#include <sstream>
#include <algorithm>
#include <iostream>
#include <cstdlib>
#include <cstdio>

namespace {

constexpr size_t kMaxRemoteItems = 35;

std::string trim(const std::string& str) {
    size_t first = str.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return "";
    }
    size_t last = str.find_last_not_of(" \t\r\n");
    return str.substr(first, last - first + 1);
}

bool endsWith(const std::string& value, const std::string& suffix) {
    if (value.size() < suffix.size()) {
        return false;
    }
    return value.compare(
        value.size() - suffix.size(),
        suffix.size(),
        suffix
    ) == 0;
}

bool isNoiseItem(const std::string& item) {
    if (item == "robots.txt" ||
        item == "last_updated.txt" ||
        item.find("archetype-catalog.xml") != std::string::npos) {
        return true;
    }
    return endsWith(item, ".md5") ||
           endsWith(item, ".sha1") ||
           endsWith(item, ".sha256") ||
           endsWith(item, ".sha512") ||
           endsWith(item, ".asc");
}

bool isFiltered(
    const std::string& pkg,
    const std::string& filterSubstring
) {
    return !filterSubstring.empty() &&
           pkg.find(filterSubstring) != std::string::npos;
}

bool isUrl(const std::string& value) {
    return value.rfind("http://", 0) == 0 ||
           value.rfind("https://", 0) == 0;
}

std::string extractTag(const std::string& xml, const std::string& tag) {
    std::string openTag = "<" + tag + ">";
    std::string closeTag = "</" + tag + ">";
    size_t start = xml.find(openTag);
    if (start == std::string::npos) {
        return "";
    }
    start += openTag.size();
    size_t end = xml.find(closeTag, start);
    if (end == std::string::npos) {
        return "";
    }
    return trim(xml.substr(start, end - start));
}

void parsePomDependencies(
    const std::string& xml,
    const std::string& rootPkg,
    const std::string& filterSubstring,
    DependencyGraph& graph
) {
    graph[rootPkg] = {};
    std::string depOpen = "<dependency>";
    std::string depClose = "</dependency>";
    size_t pos = 0;
    size_t count = 0;

    while (count < kMaxRemoteItems &&
           (pos = xml.find(depOpen, pos)) != std::string::npos) {
        size_t endPos = xml.find(depClose, pos);
        if (endPos == std::string::npos) {
            break;
        }
        std::string block = xml.substr(pos, endPos - pos + depClose.size());
        std::string artifact = extractTag(block, "artifactId");
        std::string group = extractTag(block, "groupId");
        std::string node = artifact.empty()
            ? group
            : (group.empty() ? artifact : group + ":" + artifact);

        if (!node.empty() &&
            !isNoiseItem(node) &&
            !isFiltered(node, filterSubstring)) {
            graph[rootPkg].push_back(node);
            if (graph.find(node) == graph.end()) {
                graph[node] = {};
            }
            ++count;
        }
        pos = endPos + depClose.size();
    }
}

DependencyGraph loadFromUrl(
    const std::string& baseUrl,
    const std::string& filterSubstring
) {
    DependencyGraph graph;
    std::string cleanBase = baseUrl;
    while (!cleanBase.empty() && cleanBase.back() == '/') {
        cleanBase.pop_back();
    }

    std::string tempFile = "remote_index_tmp.txt";
    std::string cmd = "curl -sL \"" + cleanBase + "/\" -o " + tempFile;
    int rc = std::system(cmd.c_str());
    if (rc != 0) {
        std::remove(tempFile.c_str());
        return graph;
    }

    std::ifstream in(tempFile);
    if (!in.is_open()) {
        std::remove(tempFile.c_str());
        return graph;
    }

    std::ostringstream buf;
    buf << in.rdbuf();
    in.close();
    std::remove(tempFile.c_str());

    std::string body = buf.str();
    if (body.find("<dependency>") != std::string::npos) {
        parsePomDependencies(body, cleanBase, filterSubstring, graph);
        return graph;
    }

    graph[cleanBase] = {};
    std::string href = "href=\"";
    size_t pos = 0;
    size_t count = 0;

    while (count < kMaxRemoteItems &&
           (pos = body.find(href, pos)) != std::string::npos) {
        pos += href.size();
        size_t endQuote = body.find('"', pos);
        if (endQuote == std::string::npos) {
            break;
        }
        std::string link = trim(body.substr(pos, endQuote - pos));
        pos = endQuote + 1;

        if (link.empty() || link == "../" || link[0] == '?' || link[0] == '/') {
            continue;
        }
        if (link.back() == '/') {
            link.pop_back();
        }
        if (!link.empty() &&
            !isNoiseItem(link) &&
            !isFiltered(link, filterSubstring)) {
            graph[cleanBase].push_back(link);
            if (graph.find(link) == graph.end()) {
                graph[link] = {};
            }
            ++count;
        }
    }
    return graph;
}

}  // namespace

DependencyGraph loadTestRepositoryGraph(
    const std::string& filePath,
    const std::string& filterSubstring
) {
    if (isUrl(filePath)) {
        return loadFromUrl(filePath, filterSubstring);
    }

    DependencyGraph graph;
    std::ifstream file(filePath);
    if (!file.is_open()) {
        return graph;
    }

    std::string line;
    while (std::getline(file, line)) {
        line = trim(line);
        if (line.empty()) {
            continue;
        }

        size_t sepPos = line.find(':');
        size_t sepLen = 1;
        if (sepPos == std::string::npos) {
            sepPos = line.find("->");
            sepLen = 2;
        }

        std::string pkg;
        std::string depsPart;
        if (sepPos != std::string::npos) {
            pkg = trim(line.substr(0, sepPos));
            depsPart = trim(line.substr(sepPos + sepLen));
        } else {
            pkg = line;
        }

        if (pkg.empty() || isFiltered(pkg, filterSubstring)) {
            continue;
        }

        if (graph.find(pkg) == graph.end()) {
            graph[pkg] = {};
        }

        std::istringstream iss(depsPart);
        std::string dep;
        while (iss >> dep) {
            if (!isFiltered(dep, filterSubstring)) {
                graph[pkg].push_back(dep);
                if (graph.find(dep) == graph.end()) {
                    graph[dep] = {};
                }
            }
        }
    }
    return graph;
}

DependencyGraph buildReverseGraph(const DependencyGraph& forwardGraph) {
    DependencyGraph reverseGraph;
    for (const auto& pair : forwardGraph) {
        if (reverseGraph.find(pair.first) == reverseGraph.end()) {
            reverseGraph[pair.first] = {};
        }
        for (const auto& dep : pair.second) {
            reverseGraph[dep].push_back(pair.first);
        }
    }
    return reverseGraph;
}

void findReverseDependenciesDfs(
    const std::string& currentPackage,
    const DependencyGraph& reverseGraph,
    std::unordered_set<std::string>& visited,
    std::unordered_set<std::string>& visiting,
    std::vector<std::string>& result
) {
    if (visiting.count(currentPackage) || visited.count(currentPackage)) {
        return;
    }

    visiting.insert(currentPackage);

    auto it = reverseGraph.find(currentPackage);
    if (it != reverseGraph.end()) {
        for (const auto& dependent : it->second) {
            if (!visiting.count(dependent) && !visited.count(dependent)) {
                result.push_back(dependent);
                findReverseDependenciesDfs(
                    dependent,
                    reverseGraph,
                    visited,
                    visiting,
                    result
                );
            }
        }
    }

    visiting.erase(currentPackage);
    visited.insert(currentPackage);
}

void printAsciiTree(
    const std::string& currentPackage,
    const DependencyGraph& graph,
    std::unordered_set<std::string>& visited,
    int depth
) {
    if (visited.count(currentPackage)) {
        for (int i = 0; i < depth; ++i) {
            std::cout << "  ";
        }
        std::cout << "- " << currentPackage << " (cyclic)\n";
        return;
    }

    for (int i = 0; i < depth; ++i) {
        std::cout << "  ";
    }
    std::cout << "- " << currentPackage << "\n";

    visited.insert(currentPackage);

    auto it = graph.find(currentPackage);
    if (it != graph.end()) {
        for (const auto& dep : it->second) {
            printAsciiTree(dep, graph, visited, depth + 1);
        }
    }

    visited.erase(currentPackage);
}

void saveD2Diagram(
    const DependencyGraph& graph,
    const std::string& outputPath
) {
    std::ofstream d2File("graph.d2");
    if (!d2File.is_open()) {
        return;
    }

    for (const auto& pair : graph) {
        for (const auto& dep : pair.second) {
            d2File << "\"" << pair.first << "\" -> \"" << dep << "\"\n";
        }
    }
    d2File.close();

    std::string command = "d2 graph.d2 " + outputPath;
    std::system(command.c_str());
}
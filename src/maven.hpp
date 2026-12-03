#ifndef MAVEN_HPP
#define MAVEN_HPP

#include <string>
#include <vector>

struct MavenDependency {
    std::string groupId;
    std::string artifactId;
    std::string version;
};

std::vector<MavenDependency> getDirectDependencies(
    const std::string& repositoryUrl,
    const std::string& packageName,
    const std::string& packageVersion,
    bool testMode
);

#endif
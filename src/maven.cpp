#include "maven.hpp"
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <cstdlib>
#include <cstdio>

namespace
{

    constexpr size_t kMaxRemoteDeps = 35;

    std::string trimStr(const std::string &s)
    {
        size_t start = s.find_first_not_of(" \t\r\n");
        if (start == std::string::npos)
        {
            return "";
        }
        size_t end = s.find_last_not_of(" \t\r\n");
        return s.substr(start, end - start + 1);
    }

    bool endsWithStr(
        const std::string &value,
        const std::string &suffix)
    {
        if (value.size() < suffix.size())
        {
            return false;
        }
        return value.compare(
                   value.size() - suffix.size(),
                   suffix.size(),
                   suffix) == 0;
    }

    bool isNoiseHref(const std::string &href)
    {
        if (href == "robots.txt" ||
            href == "last_updated.txt" ||
            href.find("archetype-catalog.xml") != std::string::npos)
        {
            return true;
        }
        return endsWithStr(href, ".md5") ||
               endsWithStr(href, ".sha1") ||
               endsWithStr(href, ".sha256") ||
               endsWithStr(href, ".sha512") ||
               endsWithStr(href, ".asc");
    }

    bool isHttpUrl(const std::string &value)
    {
        return value.rfind("http://", 0) == 0 ||
               value.rfind("https://", 0) == 0;
    }

    std::string readXmlTag(
        const std::string &xml,
        const std::string &tag)
    {
        std::string openTag = "<" + tag + ">";
        std::string closeTag = "</" + tag + ">";
        size_t start = xml.find(openTag);
        if (start == std::string::npos)
        {
            return "";
        }
        start += openTag.size();
        size_t end = xml.find(closeTag, start);
        if (end == std::string::npos)
        {
            return "";
        }
        return trimStr(xml.substr(start, end - start));
    }

    std::vector<MavenDependency> parsePomXml(
        const std::string &xml)
    {
        std::vector<MavenDependency> result;
        std::string openDep = "<dependency>";
        std::string closeDep = "</dependency>";
        size_t pos = 0;

        while ((pos = xml.find(openDep, pos)) != std::string::npos)
        {
            size_t endPos = xml.find(closeDep, pos);
            if (endPos == std::string::npos)
            {
                break;
            }
            std::string block = xml.substr(
                pos,
                endPos - pos + closeDep.size());
            MavenDependency dep;
            dep.groupId = readXmlTag(block, "groupId");
            dep.artifactId = readXmlTag(block, "artifactId");
            dep.version = readXmlTag(block, "version");
            if (!dep.groupId.empty() || !dep.artifactId.empty())
            {
                result.push_back(dep);
            }
            pos = endPos + closeDep.size();
        }
        return result;
    }

    std::vector<MavenDependency> fetchFromRemoteUrl(
        const std::string &url,
        const std::string &packageName,
        const std::string &packageVersion)
    {
        std::vector<MavenDependency> deps;
        std::string tempPath = "maven_remote_tmp.xml";
        std::string cmd =
            "curl -sL \"" + url + "\" -o " + tempPath;
        int rc = std::system(cmd.c_str());
        if (rc != 0)
        {
            std::remove(tempPath.c_str());
            return deps;
        }

        std::ifstream in(tempPath);
        if (!in.is_open())
        {
            std::remove(tempPath.c_str());
            return deps;
        }

        std::ostringstream ss;
        ss << in.rdbuf();
        in.close();
        std::remove(tempPath.c_str());

        std::string content = ss.str();
        if (content.find("<dependency>") != std::string::npos)
        {
            return parsePomXml(content);
        }

        std::string marker = "href=\"";
        size_t pos = 0;
        while (deps.size() < kMaxRemoteDeps &&
               (pos = content.find(marker, pos)) != std::string::npos)
        {
            pos += marker.size();
            size_t endQuote = content.find('"', pos);
            if (endQuote == std::string::npos)
            {
                break;
            }
            std::string href = trimStr(
                content.substr(pos, endQuote - pos));
            pos = endQuote + 1;

            if (href.empty() ||
                href == "../" ||
                href[0] == '?' ||
                href[0] == '/')
            {
                continue;
            }
            if (href.back() == '/')
            {
                href.pop_back();
            }
            if (!href.empty() && !isNoiseHref(href))
            {
                MavenDependency item;
                item.groupId = packageName;
                item.artifactId = href;
                item.version = packageVersion;
                deps.push_back(item);
            }
        }
        return deps;
    }

    std::vector<MavenDependency> loadFromLocalFile(
        const std::string &filePath,
        const std::string &packageName,
        const std::string &packageVersion)
    {
        std::ifstream file(filePath);
        if (!file.is_open())
        {
            throw std::runtime_error(
                "Test repository file not found: " + filePath);
        }

        std::ostringstream buf;
        buf << file.rdbuf();
        std::string body = buf.str();

        if (body.find("<dependency>") != std::string::npos)
        {
            return parsePomXml(body);
        }

        std::vector<MavenDependency> deps;
        std::istringstream lines(body);
        std::string line;
        while (std::getline(lines, line))
        {
            line = trimStr(line);
            if (line.empty())
            {
                continue;
            }
            size_t sep = line.find(':');
            size_t len = 1;
            if (sep == std::string::npos)
            {
                sep = line.find("->");
                len = 2;
            }
            if (sep == std::string::npos)
            {
                continue;
            }
            std::string left = trimStr(line.substr(0, sep));
            std::string right = trimStr(line.substr(sep + len));
            if (left != packageName)
            {
                continue;
            }
            std::istringstream tokens(right);
            std::string child;
            while (tokens >> child)
            {
                MavenDependency dep;
                dep.groupId = packageName;
                dep.artifactId = child;
                dep.version = packageVersion;
                deps.push_back(dep);
            }
        }
        return deps;
    }

} // namespace

std::vector<MavenDependency> getDirectDependencies(
    const std::string &repositoryUrl,
    const std::string &packageName,
    const std::string &packageVersion,
    bool testMode)
{
    if (isHttpUrl(repositoryUrl))
    {
        return fetchFromRemoteUrl(
            repositoryUrl,
            packageName,
            packageVersion);
    }
    if (testMode)
    {
        return loadFromLocalFile(
            repositoryUrl,
            packageName,
            packageVersion);
    }
    return {};
}
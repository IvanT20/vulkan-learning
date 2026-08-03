#ifndef MY_UTILS_H
#define MY_UTILS_H

#include <fstream>
#include <string>
#include <cstddef>

inline std::string readTextFile(const std::string& filePath)
{
    std::ifstream inputFile(filePath, std::ios::binary);

    if (!inputFile) return {};

    inputFile.seekg(0, std::ios::end);
    const std::size_t fileSize = inputFile.tellg();

    std::string output(fileSize, '\0');

    inputFile.seekg(0, std::ios::beg);
    inputFile.read(output.data(), fileSize);

    return output;
}

#endif
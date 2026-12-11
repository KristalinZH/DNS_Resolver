
#ifndef COMMAND_LINE_PARSER_HPP
#define COMMAND_LINE_PARSER_HPP

#include "ServerConfig.hpp"
#include <exception>
#include <string>

namespace server {

class HelpRequested final : public std::exception {};

class CommandLineParser {
public:
    [[nodiscard]]
    ServerConfig parse(int _argc, char* _argv[]) const;

    [[nodiscard]]
    static std::string usage(const std::string& _program_name);
};

}

#endif

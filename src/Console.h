// OWNER: Member 1 (Console / Config)
#pragma once
#include <iosfwd>
#include <string>
#include <vector>

class Console {
public:
    void run();                         // main menu loop

private:
    bool initialized = false;

    void handleMain(const std::string& line);
    void screenLoop(const std::string& procName);   // inside "screen -r/-s"

    // commands
    void cmdInitialize();
    void cmdScreenS(const std::vector<std::string>& t);
    void cmdScreenC(const std::string& line);
    void cmdScreenR(const std::string& name);
    void cmdScreenLs(std::ostream& out);
    void cmdReportUtil();
    void cmdProcessSmi();
    void cmdVmstat();

    static std::vector<std::string> tokenize(const std::string& s);
    static void printHeader();
};

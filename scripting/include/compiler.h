#ifndef ATG_ENGINE_SIM_COMPILER_H
#define ATG_ENGINE_SIM_COMPILER_H

#include "language_rules.h"

#include "engine_sim.h"
#include "piranha.h"

#include <cassert>
#include <string>
#include <vector>

namespace es_script {

    class Compiler {
    public:
        struct Output {
            Engine *engine = nullptr;
            Vehicle *vehicle = nullptr;
            Transmission *transmission = nullptr;
            Simulator::Parameters simulatorParameters;
            ApplicationSettings applicationSettings;

            std::vector<Function *> functions;
        };

    public:
        Compiler();
        ~Compiler();

        // What the script being executed on this thread has set so far: the script's action nodes (set_engine,
        // set_vehicle, ...) write here. Only valid inside execute(); each execute() starts from an empty Output.
        static Output *output();

        void initialize();
        // Resolve imports without the working directory (an absolute directory searched after the
        // importing file's own), and write the error log to a chosen file; the host process need not chdir.
        void addSearchPath(const std::string &path);
        void setErrorLogPath(const std::string &path) { m_errorLogPath = path; }
        bool compile(const piranha::IrPath &path);
        Output execute();
        void destroy();

    private:
        void printError(const piranha::CompilationError *err, std::ofstream &file) const;

    private:
        LanguageRules m_rules;
        piranha::Compiler *m_compiler;
        piranha::NodeProgram m_program;
        std::string m_errorLogPath = "error_log.log";
        Output m_output;

        // The Output of the compiler that is executing on this thread (the action nodes are created by piranha and
        // have no other way to reach their compiler).
        static thread_local Output *s_executing;
    };

} /* namespace es_script */

#endif /* ATG_ENGINE_SIM_COMPILER_H */
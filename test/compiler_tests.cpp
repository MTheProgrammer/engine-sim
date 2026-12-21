// The script compiler's output belongs to one run of one compiler.

#include <gtest/gtest.h>

#include "compiler.h"
#include "headless_run.h"

#include <filesystem>
#include <fstream>
#include <string>

TEST(CompilerTests, AScriptThatSetsNoEngineGivesNone) {
    // An engine is loaded first: its compiler's output must not be what the next compiler returns.
    headless::Run run;
    std::string error;
    ASSERT_TRUE(run.load("engines/atg-video-2/01_subaru_ej25_eh.mr", ENGINE_SIM_ES_DIR, ENGINE_SIM_ASSETS_DIR, 1,
        &error)) << error;
    ASSERT_NE(run.engine(), nullptr);

    namespace fs = std::filesystem;
    const fs::path script = fs::temp_directory_path() / "engine_sim_no_engine_test.mr";
    {
        std::ofstream file(script);
        file << "import \"engine_sim.mr\"\n";
    }

    es_script::Compiler compiler;
    compiler.initialize();
    compiler.addSearchPath(std::string(ENGINE_SIM_ES_DIR) + "/");
    compiler.setErrorLogPath((fs::temp_directory_path() / "engine_sim_no_engine_test.log").string());
    ASSERT_TRUE(compiler.compile(script.string().c_str()));
    const es_script::Compiler::Output output = compiler.execute();
    compiler.destroy();
    fs::remove(script);

    EXPECT_EQ(output.engine, nullptr);
    EXPECT_EQ(output.vehicle, nullptr);
    EXPECT_EQ(output.transmission, nullptr);
}

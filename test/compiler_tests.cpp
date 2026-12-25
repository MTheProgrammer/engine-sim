// The script compiler's output belongs to one run of one compiler.

#include <gtest/gtest.h>

#include "compiler.h"
#include "headless_run.h"

#include <piranha/include/ir_context_tree.h>
#include <piranha/include/ir_node.h>
#include <piranha/include/language_rules.h>
#include <piranha/include/node_program.h>
#include <piranha/include/pkey_value_lookup.h>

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

TEST(CompilerTests, ContextsAreFoundByTheirWholeChain) {
    using piranha::IrContextTree;
    piranha::IrNode a, b;
    IrContextTree root(nullptr), otherRoot(nullptr);
    IrContextTree *ab = root.newChild(&a)->newChild(&b);
    IrContextTree *sameAsAb = otherRoot.newChild(&a)->newChild(&b);
    IrContextTree *ba = root.newChild(&b)->newChild(&a);
    IrContextTree *bb = root.newChild(&b)->newChild(&b);

    EXPECT_TRUE(ab->isEqual(sameAsAb));
    EXPECT_EQ(ab->getHash(), sameAsAb->getHash());
    EXPECT_FALSE(ab->isEqual(ba));
    EXPECT_FALSE(ab->isEqual(bb));
    EXPECT_FALSE(ab->isEqual(ab->getParent()));

    piranha::PKeyValueLookup<IrContextTree, int> table;
    *table.newValue(ab) = 1;
    *table.newValue(ba) = 2;
    *table.newValue(nullptr) = 3;
    *table.newValue(sameAsAb) = 4;  // the entry of ab
    EXPECT_EQ(table.getEntryCount(), 3);
    EXPECT_EQ(*table.lookup(ab), 4);
    EXPECT_EQ(*table.lookup(ba), 2);
    EXPECT_EQ(*table.lookup(nullptr), 3);
    EXPECT_EQ(table.lookup(bb), nullptr);

    table.destroy();
    root.free();
    otherRoot.free();
}

TEST(CompilerTests, NodesAreFoundAfterOptimizing) {
    struct Rules : piranha::LanguageRules { void registerBuiltinNodeTypes() override {} } rules;
    struct Actionless : piranha::NodeContainer { Actionless() { addFlag(piranha::Node::META_ACTIONLESS); } };

    piranha::IrCompilationUnit unit;
    unit.setRules(&rules);
    piranha::NodeProgram program;
    program.setRootUnit(&unit);

    // The optimizer drops the first node, so that the others move. The program frees its nodes.
    piranha::IrNode definitions[3];
    piranha::IrContextTree root(nullptr);
    piranha::Node *nodes[] = {new Actionless, new piranha::Node, new piranha::Node};
    for (int i = 0; i < 3; ++i) {
        nodes[i]->setIrStructure(&definitions[i]);
        nodes[i]->setIrContext(&root);
        program.addNode(nodes[i]);
        program.getTopLevelContainer()->addNode(nodes[i]);
    }

    program.optimize();
    ASSERT_EQ(program.getNodeCount(), 2);
    EXPECT_EQ(program.getCachedInstance(&definitions[0], &root), nullptr);
    EXPECT_EQ(program.getCachedInstance(&definitions[1], &root), nodes[1]);
    EXPECT_EQ(program.getCachedInstance(&definitions[2], &root), nodes[2]);

    program.free();
}

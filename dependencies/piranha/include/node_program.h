#ifndef PIRANHA_NODE_PROGRAM_H
#define PIRANHA_NODE_PROGRAM_H

#include "node_container.h"
#include "pkey_value_lookup.h"
#include "ir_compilation_unit.h"
#include "language_rules.h"

#include <cstddef>
#include <unordered_map>
#include <vector>
#include <atomic>

namespace piranha {

    class Node;
    class NodeAllocator;
    class IrParserStructure;
    class IrContextTree;

    class NodeProgram {
    public:
        static const bool CheckDuplicates = true;

    public:
        NodeProgram();
        ~NodeProgram();

        void initialize();
        void optimize();
        bool execute();
        void free();

        void writeAssembly(const std::string &fname) const;

        NodeContainer *getTopLevelContainer() { return &m_topLevelContainer; }

        int getNodeCount() const { return (int)m_nodeCache.size(); }

        void addNode(Node *node);
        // To be found by its structure and context, which changed: the node calls it.
        void indexNode(Node *node);
        Node *getCachedInstance(IrParserStructure *ir, IrContextTree *context);
        Node *getCachedInstance(Node *node);

        void addContainer(IrContextTree *context, NodeContainer *container);
        NodeContainer *getContainer(IrContextTree *context);

        std::string getRuntimeError() const { return m_errorMessage; }
        void throwRuntimeError(const std::string &msg, Node *node);

        void setRootUnit(IrCompilationUnit *unit) { m_rootUnit = unit; }
        IrCompilationUnit *getRootUnit() const { return m_rootUnit; }

        void setRootContext(IrContextTree *context) { m_rootContext = context; }
        IrContextTree *getRootContext() const { return m_rootContext; }

        NodeAllocator *getNodeAllocator() { return m_rootUnit->getRules()->getNodeAllocator(); }

        void kill() { m_kill = true; }
        bool isKilled() const { return m_kill; }

    protected:
        bool m_initialized;

        IrContextTree *m_rootContext;
        IrCompilationUnit *m_rootUnit;

        NodeContainer m_topLevelContainer;
        PKeyValueLookup<IrContextTree, NodeContainer *> m_containers;

        std::vector<Node *> m_nodeCache;

        // Where each node is in m_nodeCache, and the nodes by the hash of their structure and context: of now and of
        // before, so that a match has to be checked.
        std::unordered_map<Node *, int> m_nodePositions;
        std::unordered_multimap<std::size_t, int> m_nodeIndex;
        static std::size_t hash(const IrParserStructure *ir, const IrContextTree *context);

        bool m_runtimeError;
        std::string m_errorMessage;
        Node *m_errorNode;

        std::atomic<bool> m_kill = false;
    };

} /* namespace piranha */

#endif /* PIRANHA_NODE_PROGRAM_H */

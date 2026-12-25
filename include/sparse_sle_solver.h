#ifndef ATG_ENGINE_SIM_SPARSE_SLE_SOLVER_H
#define ATG_ENGINE_SIM_SPARSE_SLE_SOLVER_H

#include "scs.h"

#include <cstdint>
#include <vector>

// The constraint solver's Gauss-Seidel solver, with the same results to the last bit, which leaves out the zeros: two
// constraints act on each other only through a body they share, and in an engine each shares one with a few others.
class SparseSleSolver : public atg_scs::GaussSeidelSleSolver {
    public:
        bool solveWithLimits(
            atg_scs::SparseMatrix<3> &J,
            atg_scs::Matrix &W,
            atg_scs::Matrix &right,
            atg_scs::Matrix &limits,
            atg_scs::Matrix *result,
            atg_scs::Matrix *previous) override;

    private:
        static constexpr int Entries = 2;  // bodies per constraint
        static constexpr int Stride = 3;   // x, y, angle

        void findNeighbours(const uint8_t *blocks, int n);

        std::vector<uint8_t> m_blocks;  // the body of each constraint's entry, that the lists below are for
        std::vector<int> m_rowStart;    // of each constraint, where its neighbours begin in m_neighbours
        std::vector<int> m_neighbours;  // the other constraints on its bodies, in order
        std::vector<double> m_coupling;
        std::vector<double> m_inverseDiagonal;
        std::vector<double> m_right, m_min, m_max, m_lambda;
};

#endif /* ATG_ENGINE_SIM_SPARSE_SLE_SOLVER_H */

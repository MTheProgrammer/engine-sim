#include <gtest/gtest.h>

#include "../include/gas_system.h"
#include "../include/sparse_sle_solver.h"

#include <cmath>

namespace {

double noise(int i) { return std::sin(12.9898 * i + 1.0); }  // -1 to 1, the same every time

// A chain of bodies, each held to the one before it by two constraints; some to the world alone, and some limited.
void solveChain(atg_scs::SleSolver *solver, int bodies, double *solution) {
    const int n = 2 * bodies;
    atg_scs::SparseMatrix<3> J;
    atg_scs::Matrix W(1, 3 * bodies), right(1, n), limits(2, n), lambda(1, n, 0.0);
    J.initialize(3 * bodies, n);
    for (int i = 0; i < 3 * bodies; ++i) W.set(0, i, 1.0 + 0.5 * noise(i));
    for (int i = 0; i < n; ++i) {
        const int body = i / 2;
        for (int entry = 0; entry < 2; ++entry) {
            if (body - entry < 0) {
                J.setEmpty(i, entry);
                continue;
            }
            J.setBlock(i, entry, static_cast<uint8_t>(body - entry));
            for (int k = 0; k < 3; ++k) {
                const double own = (k == i % 2) ? 2.0 : 0.0;
                J.set(i, entry, k, (entry == 0 ? own : -0.4 * own) + 0.2 * noise(7 * i + 3 * entry + k));
            }
        }
        right.set(0, i, 10 * noise(31 * i));
        const double limit = (i % 5 == 0) ? 0.5 : 1E9;
        limits.set(0, i, -limit);
        limits.set(1, i, limit);
    }

    EXPECT_TRUE(solver->solveWithLimits(J, W, right, limits, &lambda, &lambda));
    for (int i = 0; i < n; ++i) solution[i] = lambda.get(0, i);

    J.destroy();
    W.destroy();
    right.destroy();
    limits.destroy();
    lambda.destroy();
}

}  // namespace

TEST(SparseSleSolverTests, SolvesAsTheDenseOneDoes) {
    SparseSleSolver sparse;  // one for all sizes: what it remembers of the last problem must not leak into the next
    for (int bodies : { 1, 5, 20, 5 }) {
        atg_scs::GaussSeidelSleSolver dense;
        double expected[40] = {}, actual[40] = {};
        solveChain(&dense, bodies, expected);
        solveChain(&sparse, bodies, actual);
        for (int i = 0; i < 2 * bodies; ++i) {
            EXPECT_NEAR(actual[i], expected[i], 1E-12 * (1 + std::abs(expected[i]))) << bodies << " bodies, " << i;
        }
    }
}

TEST(GasSystemTests, AShutValveMovesNothing) {
    GasSystem hot, cold;
    hot.initialize(units::pressure(30.0, units::atm), units::volume(100, units::cc), units::celcius(1500.0));
    cold.initialize(units::pressure(1.0, units::atm), units::volume(300, units::cc), units::celcius(25.0));
    GasSystem::FlowParameters params;
    params.k_flow = 0;
    params.dt = 1E-5;
    params.direction_x = 1.0;
    params.direction_y = 0.0;
    params.crossSectionArea_0 = params.crossSectionArea_1 = units::area(10, units::cm2);
    params.system_0 = &hot;
    params.system_1 = &cold;
    const double n = hot.n(), energy = hot.kineticEnergy(), coldEnergy = cold.kineticEnergy();
    EXPECT_EQ(GasSystem::flow(params), 0.0);
    EXPECT_EQ(hot.n(), n);
    EXPECT_EQ(hot.kineticEnergy(), energy);
    EXPECT_EQ(cold.kineticEnergy(), coldEnergy);

    params.k_flow = GasSystem::k_28inH2O(100);
    EXPECT_GT(GasSystem::flow(params), 0.0);
}

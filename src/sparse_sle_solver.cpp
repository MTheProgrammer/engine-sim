#include "../include/sparse_sle_solver.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace {
    constexpr uint8_t NoBody = 0xFF;

    // The library keeps these to itself.
    struct Contents : atg_scs::SparseMatrix<3> {
        static const uint8_t *blocks(const atg_scs::SparseMatrix<3> &matrix) { return matrix.*(&Contents::m_blockData); }
        static double *const *rows(const atg_scs::SparseMatrix<3> &matrix) { return matrix.*(&Contents::m_matrix); }
    };
}

void SparseSleSolver::findNeighbours(const uint8_t *blocks, int n) {
    m_blocks.assign(blocks, blocks + static_cast<size_t>(n) * Entries);
    m_rowStart.assign(1, 0);
    m_neighbours.clear();
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < n; ++j) {
            bool shared = false;
            for (int k = 0; k < Entries; ++k) {
                for (int l = 0; l < Entries; ++l) {
                    const uint8_t body = blocks[i * Entries + k];
                    shared = shared || (body != NoBody && body == blocks[j * Entries + l]);
                }
            }

            if (shared && i != j) m_neighbours.push_back(j);
        }

        m_rowStart.push_back(static_cast<int>(m_neighbours.size()));
    }

    m_coupling.resize(m_neighbours.size());
    m_inverseDiagonal.resize(n);
    m_right.resize(n);
    m_min.resize(n);
    m_max.resize(n);
    m_lambda.resize(n);
}

bool SparseSleSolver::solveWithLimits(
    atg_scs::SparseMatrix<3> &J,
    atg_scs::Matrix &W,
    atg_scs::Matrix &right,
    atg_scs::Matrix &limits,
    atg_scs::Matrix *result,
    atg_scs::Matrix *previous)
{
    const int n = right.getHeight();
    if (result->getHeight() != n) {
        result->initialize(1, n);
    }

    if (previous != nullptr && previous != result && previous->getHeight() == n) {
        result->set(previous);
    }

    const uint8_t *blocks = Contents::blocks(J);
    double *const *rows = Contents::rows(J);
    if (m_blocks.size() != static_cast<size_t>(n) * Entries
        || !std::equal(m_blocks.begin(), m_blocks.end(), blocks))
    {
        findNeighbours(blocks, n);
    }

    for (int i = 0; i < n; ++i) {
        // Row i of J * W * transpose(J)
        double scaled[Entries * Stride] = {};
        for (int k = 0; k < Entries; ++k) {
            const uint8_t body = blocks[i * Entries + k];
            if (body == NoBody) continue;
            for (int m = 0; m < Stride; ++m) {
                scaled[k * Stride + m] = W.get(0, body * Stride + m) * rows[i][k * Stride + m];
            }
        }

        const auto coupling = [&](int j) {
            double dot = 0;
            for (int k = 0; k < Entries; ++k) {
                const uint8_t body = blocks[i * Entries + k];
                if (body == NoBody) continue;
                for (int l = 0; l < Entries; ++l) {
                    if (body != blocks[j * Entries + l]) continue;
                    for (int m = 0; m < Stride; ++m) {
                        dot += scaled[k * Stride + m] * rows[j][l * Stride + m];
                    }
                }
            }
            return dot;
        };

        for (int a = m_rowStart[i]; a < m_rowStart[i + 1]; ++a) {
            m_coupling[a] = coupling(m_neighbours[a]);
        }

        m_inverseDiagonal[i] = 1 / coupling(i);
        m_right[i] = right.get(0, i);
        m_min[i] = limits.get(0, i);
        m_max[i] = limits.get(1, i);
        m_lambda[i] = result->get(0, i);
    }

    bool converged = false;
    for (int iteration = 0; iteration < m_maxIterations && !converged; ++iteration) {
        double maxDifference = 0.0;
        for (int i = 0; i < n; ++i) {
            double s0 = 0.0, s1 = 0.0;
            int a = m_rowStart[i];
            const int end = m_rowStart[i + 1];
            for (; a < end && m_neighbours[a] < i; ++a) {
                s0 += m_coupling[a] * m_lambda[m_neighbours[a]];
            }

            for (; a < end; ++a) {
                s1 += m_coupling[a] * m_lambda[m_neighbours[a]];
            }

            const double next = m_inverseDiagonal[i] * (m_right[i] - s0 - s1);
            const double x = std::fmax(m_min[i], std::fmin(m_max[i], next));

            const double least = std::fmax(1E-3, std::abs(m_lambda[i]));
            const double delta = std::abs(x - m_lambda[i]) / least;
            maxDifference = (delta > maxDifference) ? delta : maxDifference;

            m_lambda[i] = x;
        }

        converged = maxDifference < m_minDelta;
    }

    for (int i = 0; i < n; ++i) {
        result->set(0, i, m_lambda[i]);
    }

    return converged;
}

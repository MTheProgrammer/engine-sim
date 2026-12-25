#include "../include/engine.h"

#include "../include/constants.h"
#include "../include/units.h"
#include "../include/fuel.h"
#include "../include/piston_engine_simulator.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <assert.h>

Engine::Engine() {
    m_name = "";

    m_crankshaftCount = 0;
    m_cylinderBankCount = 0;
    m_cylinderCount = 0;
    m_intakeCount = 0;
    m_exhaustSystemCount = 0;
    m_turbochargerCount = 0;
    m_starterSpeed = 0;
    m_starterTorque = 0;
    m_dynoMinSpeed = 0;
    m_dynoMaxSpeed = 0;
    m_dynoHoldStep = 0;
    m_redline = 0;

    m_throttle = nullptr;
    m_throttleValue = 0.0;
    m_hasInjectionPump = false;

    m_initialSimulationFrequency = 10000.0;
    m_initialHighFrequencyGain = 0.01;
    m_initialJitter = 0.5;
    m_initialNoise = 1.0;
    m_initialLeveling = 0.75;
    m_initialBlockVolume = 1.0;
    m_initialMechanicalVolume = 1.0;
    m_initialTimingVolume = 1.0;
    m_initialIntakeVolume = 1.0;
    m_initialPipeVolume = 1.0;
    m_timingTeeth = 21;
    m_timingDrive = TimingDrive::Chain;
}

Engine::~Engine() {
}

void Engine::initialize(const Parameters &params) {
    m_crankshaftCount = params.crankshaftCount;
    m_cylinderCount = params.cylinderCount;
    m_cylinderBankCount = params.cylinderBanks;
    m_exhaustSystemCount = params.exhaustSystemCount;
    m_intakeCount = params.intakeCount;
    m_turbochargerCount = params.turbochargerCount;
    m_starterTorque = params.starterTorque;
    m_starterSpeed = params.starterSpeed;
    m_dynoMinSpeed = params.dynoMinSpeed;
    m_dynoMaxSpeed = params.dynoMaxSpeed;
    m_dynoHoldStep = params.dynoHoldStep;
    m_redline = params.redline;
    m_name = params.name;
    m_throttle = params.throttle;
    m_initialHighFrequencyGain = params.initialHighFrequencyGain;
    m_initialSimulationFrequency = params.initialSimulationFrequency;
    m_initialJitter = params.initialJitter;
    m_initialNoise = params.initialNoise;
    m_initialLeveling = params.initialLeveling;
    m_initialBlockVolume = params.initialBlockVolume;
    m_initialMechanicalVolume = params.initialMechanicalVolume;
    m_initialTimingVolume = params.initialTimingVolume;
    m_initialIntakeVolume = params.initialIntakeVolume;
    m_initialPipeVolume = params.initialPipeVolume;
    m_timingTeeth = params.timingTeeth;
    m_timingDrive = params.timingDrive;

    m_crankshafts = std::vector<Crankshaft>(m_crankshaftCount);
    m_cylinderBanks = std::vector<CylinderBank>(m_cylinderBankCount);
    m_heads = std::vector<CylinderHead>(m_cylinderBankCount);
    m_pistons = std::vector<Piston>(m_cylinderCount);
    m_connectingRods = std::vector<ConnectingRod>(m_cylinderCount);
    m_exhaustSystems = std::vector<ExhaustSystem>(m_exhaustSystemCount);
    m_intakes = std::vector<Intake>(m_intakeCount);
    m_combustionChambers = std::vector<CombustionChamber>(m_cylinderCount);
    m_turbochargers = std::vector<Turbocharger>(m_turbochargerCount);

    for (int i = 0; i < m_exhaustSystemCount; ++i) {
        m_exhaustSystems[i].m_index = i;
    }

    for (int i = 0; i < m_turbochargerCount; ++i) {
        m_turbochargers[i].setIndex(i);
    }

    for (int i = 0; i < m_cylinderCount; ++i) {
        m_combustionChambers[i].setEngine(this);
    }

    setRandomSeed(1);
}

void Engine::setInjectionPump(const InjectionPump::Parameters &params) {
    m_injectionPump.initialize(params);
    m_hasInjectionPump = true;
}

void Engine::setRandomSeed(uint32_t seed) {
    for (int i = 0; i < m_cylinderCount; ++i) {
        m_combustionChambers[i].setRandomSeed(seed * 7919u + static_cast<uint32_t>(i) + 1);
    }
}

void Engine::destroy() {
    for (int i = 0; i < m_crankshaftCount; ++i) {
        m_crankshafts[i].destroy();
    }

    for (int i = 0; i < m_cylinderCount; ++i) {
        m_pistons[i].destroy();
        m_connectingRods[i].destroy();
        m_combustionChambers[i].destroy();
    }

    for (int i = 0; i < m_exhaustSystemCount; ++i) {
        m_exhaustSystems[i].destroy();
    }

    for (int i = 0; i < m_intakeCount; ++i) {
        m_intakes[i].destroy();
    }

    m_ignitionModule.destroy();

    for (Function *function : m_ownedFunctions) {
        function->destroy();
        delete function;
    }
    m_ownedFunctions.clear();
    m_ownedParts.clear();

    if (m_throttle != nullptr) delete m_throttle;
    m_crankshafts.clear();
    m_cylinderBanks.clear();
    m_heads.clear();
    m_pistons.clear();
    m_connectingRods.clear();
    m_exhaustSystems.clear();
    m_intakes.clear();
    m_combustionChambers.clear();
    m_turbochargers.clear();
    m_turbochargerCount = 0;
    m_throttle = nullptr;
}

Crankshaft *Engine::getOutputCrankshaft() const {
    return &m_crankshafts[0];
}

void Engine::setSpeedControl(double s) {
    m_throttle->setSpeedControl(s);
}

double Engine::getSpeedControl() {
    return m_throttle->getSpeedControl();
}

void Engine::setThrottle(double throttle) {
    for (int i = 0; i < m_intakeCount; ++i) {
        m_intakes[i].m_throttle = throttle;
    }

    m_throttleValue = throttle;
}

double Engine::getThrottle() const {
    return m_throttleValue;
}

double Engine::getThrottlePlateAngle() const {
    return (1 - m_intakes[0].getThrottlePlatePosition()) * (constants::pi / 2);
}

// Where a rod sits at a crank angle, without the rigid-body solver: its big-end journal (p_x, p_y), its body angle
// theta (as ConnectingRod::m_body.theta: 0 with the rod along +y) and its piston's position s along the bank. False
// if the rod cannot reach the bore there. A slave rod hangs from a journal on its master rod, placed first.
static bool placeRod(
    const ConnectingRod &rod,
    const CylinderBank &bank,
    double crankshaftAngle,
    double *p_x,
    double *p_y,
    double *theta,
    double *s)
{
    const int journal = rod.getJournal();  // as the simulator places it (PistonEngineSimulator::placeCylinder)
    if (rod.getMasterRod() != nullptr) {
        ConnectingRod *master = rod.getMasterRod();
        double master_x, master_y, master_theta, master_s;
        const bool succeeded = placeRod(
            *master,
            *master->getPiston()->getCylinderBank(),
            crankshaftAngle,
            &master_x,
            &master_y,
            &master_theta,
            &master_s);

        if (!succeeded) {
            return false;
        }

        // The journal's position in the master rod's frame is relative to the rod's centre; here the master is
        // known by its big end, so take it relative to that.
        double l_x, l_y;
        master->getRodJournalPositionLocal(journal, &l_x, &l_y);
        l_y -= master->getBigEndLocal();

        const double dx = std::cos(master_theta);
        const double dy = std::sin(master_theta);
        *p_x = master_x + (dx * l_x - dy * l_y);
        *p_y = master_y + (dy * l_x + dx * l_y);
    }
    else {
        double l_x, l_y;
        rod.getCrankshaft()->getRodJournalPositionLocal(journal, &l_x, &l_y);

        const double dx = std::cos(crankshaftAngle);
        const double dy = std::sin(crankshaftAngle);
        *p_x = rod.getCrankshaft()->getPosX() + (dx * l_x - dy * l_y);
        *p_y = rod.getCrankshaft()->getPosY() + (dy * l_x + dx * l_y);
    }

    // (bank->m_x + bank->m_dx * s - p_x)^2 + (bank->m_y + bank->m_dy * s - p_y)^2 = (rod->m_length)^2
    const double a = bank.getDx() * bank.getDx() + bank.getDy() * bank.getDy();
    const double b = -2 * bank.getDx() * ((*p_x) - bank.getX()) - 2 * bank.getDy() * ((*p_y) - bank.getY());
    const double c =
        ((*p_x) - bank.getX()) * ((*p_x) - bank.getX())
        + ((*p_y) - bank.getY()) * ((*p_y) - bank.getY())
        - rod.getLength() * rod.getLength();

    const double det = b * b - 4 * a * c;
    if (det < 0) return false;

    const double sqrt_det = std::sqrt(det);
    const double s0 = (-b + sqrt_det) / (2 * a);
    const double s1 = (-b - sqrt_det) / (2 * a);

    *s = std::max(s0, s1);
    if (*s < 0) return false;

    // From the big end to the little end (on the bank's axis at s).
    const double rod_x = (bank.getX() + bank.getDx() * (*s)) - (*p_x);
    const double rod_y = (bank.getY() + bank.getDy() * (*s)) - (*p_y);
    *theta = std::atan2(rod_y, rod_x) - constants::pi / 2;

    return true;
}

void Engine::calculateDisplacement() {
    // There is a closed-form/correct way to do this which I really
    // don't feel like deriving right now, so I'm just going with this
    // numerical approximation.
    constexpr int Resolution = 1000;

    std::vector<double> min_s(static_cast<size_t>(m_cylinderCount), DBL_MAX);
    std::vector<double> max_s(static_cast<size_t>(m_cylinderCount), -DBL_MAX);

    for (int j = 0; j < Resolution; ++j) {
        const double crankshaftAngle = 2 * (j / static_cast<double>(Resolution)) * constants::pi;

        for (int i = 0; i < m_cylinderCount; ++i) {
            const Piston &piston = m_pistons[i];
            const CylinderBank &bank = *piston.getCylinderBank();
            const ConnectingRod &rod = *piston.getRod();

            double p_x, p_y;
            double theta;
            double s;
            if (!placeRod(
                rod,
                bank,
                crankshaftAngle,
                &p_x,
                &p_y,
                &theta,
                &s))
            {
                continue;
            }

            min_s[i] = std::min(min_s[i], s);
            max_s[i] = std::max(max_s[i], s);
        }
    }

    double displacement = 0;
    for (int i = 0; i < m_cylinderCount; ++i) {
        const Piston &piston = m_pistons[i];
        const CylinderBank &bank = *piston.getCylinderBank();

        if (min_s[i] < max_s[i]) {
            const double r = bank.getBore() / 2.0;
            displacement += constants::pi * r * r * (max_s[i] - min_s[i]);
        }
    }

    m_displacement = displacement;
}

double Engine::getIntakeFlowRate() const {
    double airIntake = 0;
    for (int i = 0; i < m_intakeCount; ++i) {
        airIntake += m_intakes[i].m_flowRate;
    }

    return airIntake;
}

void Engine::update(double dt) {
    m_throttle->update(dt, this);
}

double Engine::getManifoldPressure() const {
    double pressureSum = 0.0;
    for (int i = 0; i < m_intakeCount; ++i) {
        pressureSum += m_intakes[i].m_system.pressure();
    }

    return pressureSum / m_intakeCount;
}

double Engine::getIntakeAfr() const {
    if (isCompressionIgnition()) {
        // Air only in the intake: the AFR of the last injection in each cylinder (those that had fuel). Above the
        // governor, the last drops of fuel read as an absurdly lean mixture: cap it where a gauge would.
        double sum = 0.0;
        int count = 0;
        for (int i = 0; i < m_cylinderCount; ++i) {
            const double afr = m_combustionChambers[i].lastEventAfr();
            if (afr > 0) {
                sum += afr;
                ++count;
            }
        }

        return (count > 0) ? std::fmin(sum / count, 999.0) : 0.0;
    }

    double totalOxygen = 0.0;
    double totalFuel = 0.0;
    for (int i = 0; i < m_intakeCount; ++i) {
        totalOxygen += m_intakes[i].m_system.n_o2();
        totalFuel += m_intakes[i].m_system.n_fuel();
    }


    if (totalFuel == 0) return 0;
    else {
        return
            (molar_mass::oxygen * totalOxygen / 0.21)
            / (totalFuel * molar_mass::octane);
    }
}

double Engine::getExhaustO2() const {
    double totalInert = 0.0;
    double totalOxygen = 0.0;
    double totalFuel = 0.0;
    for (int i = 0; i < m_exhaustSystemCount; ++i) {
        totalInert += m_exhaustSystems[i].m_system.n_inert();
        totalOxygen += m_exhaustSystems[i].m_system.n_o2();
        totalFuel += m_exhaustSystems[i].m_system.n_fuel();
    }


    if (totalFuel == 0) return 0;
    else {
        return
            (molar_mass::oxygen * totalOxygen)
            / (
                totalFuel * molar_mass::octane
                + molar_mass::nitrogen * totalInert
                + molar_mass::oxygen * totalOxygen);
    }
}

void Engine::resetFuelConsumption() {
    for (int i = 0; i < m_intakeCount; ++i) {
        m_intakes[i].m_totalFuelInjected = 0;
    }

    for (int i = 0; i < m_cylinderCount; ++i) {
        m_combustionChambers[i].resetTotalInjectedMass();
    }
}

double Engine::getTotalFuelMassConsumed() const {
    double n_fuelConsumed = 0;
    for (int i = 0; i < m_intakeCount; ++i) {
        n_fuelConsumed += m_intakes[i].m_totalFuelInjected;
    }

    double injected = 0;
    for (int i = 0; i < m_cylinderCount; ++i) {
        injected += m_combustionChambers[i].getTotalInjectedMass();
    }

    return n_fuelConsumed * m_fuel.getMolecularMass() + injected;
}

double Engine::getTotalVolumeFuelConsumed() const {
    return getTotalFuelMassConsumed() / m_fuel.getDensity();
}

int Engine::getMaxDepth() const {
    int maxDepth = 0;
    for (int i = 0; i < m_crankshaftCount; ++i) {
        maxDepth = std::max(m_crankshafts[i].getRodJournalCount(), maxDepth);
    }

    return maxDepth;
}

Simulator *Engine::createSimulator(Vehicle *vehicle, Transmission *transmission) {
    PistonEngineSimulator *simulator = new PistonEngineSimulator;
    Simulator::Parameters simulatorParams;
    simulatorParams.systemType = Simulator::SystemType::NsvOptimized;
    simulator->initialize(simulatorParams);

    simulator->loadSimulation(this, vehicle, transmission);
    simulator->setFluidSimulationSteps(8);

    return static_cast<Simulator *>(simulator);
}

double Engine::getRpm() const {
    if (m_crankshaftCount == 0) return 0;
    else return std::abs(units::toRpm(getCrankshaft(0)->m_body.v_theta));
}

double Engine::getSpeed() const {
    if (m_crankshaftCount == 0) return 0;
    else return std::abs(getCrankshaft(0)->m_body.v_theta);
}

bool Engine::isSpinningCw() const {
    return getOutputCrankshaft()->m_body.v_theta <= 0;
}

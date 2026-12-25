#include "../include/piston_engine_simulator.h"

#include "../include/constants.h"
#include "../include/units.h"

#include <cmath>
#include <assert.h>
#include <algorithm>
#include <iterator>

namespace {
    // Exhaust gauge pressure (Pa) to the synthesizer's input.
    constexpr double PressureToSample = 1600;

    // The peak of an exhaust pulse at full load (Pa, gauge), typically.
    constexpr double FullLoadExhaustPressure = 3.0E4;
}

PistonEngineSimulator::PistonEngineSimulator() {
    m_derivativeFilter.m_dt = 1.0;
    m_fluidSimulationSteps = 8;
    m_airDrawn = 0;
    std::fill(std::begin(m_lastGasPressure), std::end(m_lastGasPressure), 0.0);
    m_gasPressureKnown = false;
    m_airFlow[0] = m_airFlow[1] = 0;
}

PistonEngineSimulator::~PistonEngineSimulator() {
    assert(m_crankConstraints.empty());
    assert(m_linkConstraints.empty());
}

void PistonEngineSimulator::loadSimulation(Engine *engine, Vehicle *vehicle, Transmission *transmission) {
    Simulator::loadSimulation(engine, vehicle, transmission);

    const int crankCount = m_engine->getCrankshaftCount();
    const int cylinderCount = m_engine->getCylinderCount();

    if (crankCount <= 0) return;

    m_crankConstraints = std::vector<atg_scs::FixedPositionConstraint>(static_cast<size_t>(crankCount));
    m_cylinderWallConstraints = std::vector<atg_scs::LineConstraint>(static_cast<size_t>(cylinderCount));
    m_linkConstraints = std::vector<atg_scs::LinkConstraint>(static_cast<size_t>(cylinderCount) * 2);
    m_crankshaftFrictionConstraints =
        std::vector<atg_scs::RotationFrictionConstraint>(static_cast<size_t>(crankCount));
    m_crankshaftLinks = std::vector<atg_scs::ClutchConstraint>(static_cast<size_t>(crankCount - 1));
    m_delayFilters = std::vector<DelayFilter>(static_cast<size_t>(cylinderCount));

    // Stiffness and damping of the constraints' position correction.
    constexpr double ks = 5000;
    constexpr double kd = 10;

    for (int i = 0; i < crankCount; ++i) {
        Crankshaft *outputShaft = m_engine->getCrankshaft(0);
        Crankshaft *crankshaft = m_engine->getCrankshaft(i);

        m_crankConstraints[i].setBody(&crankshaft->m_body);
        m_crankConstraints[i].setWorldPosition(
            crankshaft->getPosX(),
            crankshaft->getPosY());
        m_crankConstraints[i].setLocalPosition(0.0, 0.0);
        m_crankConstraints[i].m_kd = kd;
        m_crankConstraints[i].m_ks = ks;

        crankshaft->m_body.p_x = crankshaft->getPosX();
        crankshaft->m_body.p_y = crankshaft->getPosY();
        crankshaft->m_body.theta = 0;
        crankshaft->m_body.m =
            crankshaft->getMass() + crankshaft->getFlywheelMass();
        crankshaft->m_body.I = crankshaft->getMomentOfInertia();

        m_crankshaftFrictionConstraints[i].m_minTorque = -crankshaft->getFrictionTorque();
        m_crankshaftFrictionConstraints[i].m_maxTorque = crankshaft->getFrictionTorque();
        m_crankshaftFrictionConstraints[i].setBody(&m_engine->getCrankshaft(i)->m_body);

        m_system->addRigidBody(&m_engine->getCrankshaft(i)->m_body);
        m_system->addConstraint(&m_crankConstraints[i]);
        m_system->addConstraint(&m_crankshaftFrictionConstraints[i]);

        if (crankshaft != outputShaft) {
            atg_scs::ClutchConstraint *crankLink = &m_crankshaftLinks[i - 1];
            crankLink->setBody1(&outputShaft->m_body);
            crankLink->setBody2(&crankshaft->m_body);

            m_system->addConstraint(crankLink);
        }
    }

    m_transmission->addToSystem(m_system, &m_vehicleMass, m_vehicle, m_engine);
    m_vehicle->addToSystem(m_system, &m_vehicleMass);

    m_vehicleDrag.initialize(&m_vehicleMass, m_vehicle);
    m_system->addConstraint(&m_vehicleDrag);

    m_vehicleMass.reset();
    m_vehicleMass.m = 1.0;
    m_vehicleMass.I = 1.0;
    m_system->addRigidBody(&m_vehicleMass);

    for (int i = 0; i < cylinderCount; ++i) {
        Piston *piston = m_engine->getPiston(i);
        ConnectingRod *connectingRod = piston->getRod();

        CylinderBank *bank = piston->getCylinderBank();
        const double dx = std::cos(bank->getAngle() + constants::pi / 2);
        const double dy = std::sin(bank->getAngle() + constants::pi / 2);

        m_cylinderWallConstraints[i].setBody(&piston->m_body);
        m_cylinderWallConstraints[i].m_dx = dx;
        m_cylinderWallConstraints[i].m_dy = dy;
        m_cylinderWallConstraints[i].m_local_x = 0.0;
        m_cylinderWallConstraints[i].m_local_y = piston->getWristPinLocation();
        m_cylinderWallConstraints[i].m_p0_x = bank->getX();
        m_cylinderWallConstraints[i].m_p0_y = bank->getY();
        m_cylinderWallConstraints[i].m_ks = ks;
        m_cylinderWallConstraints[i].m_kd = kd;

        piston->setCylinderConstraint(&m_cylinderWallConstraints[i]);

        m_linkConstraints[i * 2 + 0].setBody1(&connectingRod->m_body);
        m_linkConstraints[i * 2 + 0].setBody2(&piston->m_body);
        m_linkConstraints[i * 2 + 0]
            .setLocalPosition1(0.0, connectingRod->getLittleEndLocal());
        m_linkConstraints[i * 2 + 0].setLocalPosition2(0.0, piston->getWristPinLocation());
        m_linkConstraints[i * 2 + 0].m_ks = ks;
        m_linkConstraints[i * 2 + 0].m_kd = kd;

        double journal_x = 0.0, journal_y = 0.0;
        if (connectingRod->getMasterRod() == nullptr) {
            Crankshaft *crankshaft = connectingRod->getCrankshaft();
            crankshaft->getRodJournalPositionLocal(
                connectingRod->getJournal(),
                &journal_x,
                &journal_y);
            m_linkConstraints[i * 2 + 1].setBody2(&crankshaft->m_body);
        }
        else {
            connectingRod->getMasterRod()->getRodJournalPositionLocal(
                connectingRod->getJournal(),
                &journal_x,
                &journal_y);
            m_linkConstraints[i * 2 + 1].setBody2(&connectingRod->getMasterRod()->m_body);
        }

        m_linkConstraints[i * 2 + 1].setBody1(&connectingRod->m_body);
        m_linkConstraints[i * 2 + 1]
            .setLocalPosition1(0.0, connectingRod->getBigEndLocal());
        m_linkConstraints[i * 2 + 1]
            .setLocalPosition2(journal_x, journal_y);
        m_linkConstraints[i * 2 + 1].m_ks = ks;
        m_linkConstraints[i * 2 + 1].m_kd = kd;

        piston->m_body.m = piston->getMass();
        piston->m_body.I = 1.0;

        connectingRod->m_body.m = connectingRod->getMass();
        connectingRod->m_body.I = connectingRod->getMomentOfInertia();

        m_system->addRigidBody(&piston->m_body);
        m_system->addRigidBody(&connectingRod->m_body);
        m_system->addConstraint(&m_linkConstraints[i * 2 + 0]);
        m_system->addConstraint(&m_linkConstraints[i * 2 + 1]);
        m_system->addConstraint(&m_cylinderWallConstraints[i]);
        m_system->addForceGenerator(m_engine->getChamber(i));
    }

    m_dyno.connectCrankshaft(m_engine->getOutputCrankshaft());
    m_system->addConstraint(&m_dyno);

    m_starterMotor.connectCrankshaft(m_engine->getOutputCrankshaft());
    m_starterMotor.m_maxTorque = m_engine->getStarterTorque();
    m_starterMotor.m_rotationSpeed = -m_engine->getStarterSpeed();
    m_system->addConstraint(&m_starterMotor);

    placeAndInitialize();
    initializeSynthesizer();
    initializeSound();
    initializePipes();
    for (int i = 0; i < cylinderCount; ++i) {
        CombustionChamber *chamber = m_engine->getChamber(i);
        chamber->setPipeTuning(
            chamber->getCylinderHead()->getExhaustSystem(chamber->getPiston()->getCylinderIndex())->getPipeTuning());
    }
}

// What the synthesizer needs to know of the engine: its size, its pipes, and how loud its exhaust gets.
void PistonEngineSimulator::initializeSound() {
    const int cylinderCount = m_engine->getCylinderCount();

    m_engine->calculateDisplacement();
    double intakeLength = 0;
    for (int i = 0; i < m_engine->getIntakeCount(); ++i) {
        intakeLength += m_engine->getIntake(i)->getRunnerLength() / m_engine->getIntakeCount();
    }

    EngineNoise::Parameters noise;
    noise.cylinderVolume = m_engine->getDisplacement() / cylinderCount;
    noise.displacement = m_engine->getDisplacement();
    noise.intakeLength = intakeLength;
    noise.timingTeeth = m_engine->getTimingTeeth();
    synthesizer().initializeEngineNoise(noise);

    for (int i = 0; i < m_engine->getExhaustSystemCount(); ++i) {
        ExhaustSystem *exhaust = m_engine->getExhaustSystem(i);
        double loudest = 0;
        for (int j = 0; j < cylinderCount; ++j) {
            Piston *piston = m_engine->getPiston(j);
            if (m_engine->getHead(piston->getCylinderBank()->getIndex())->getExhaustSystem(piston->getCylinderIndex())
                == exhaust)
            {
                loudest = std::max(loudest, exhaustGain(j));
            }
        }

        const Turbocharger *turbo = exhaust->getTurbocharger();
        synthesizer().setExhaust(
            i,
            FullLoadExhaustPressure * loudest,
            (turbo != nullptr) ? turbo->getIndex() : -1,
            (turbo != nullptr) ? turbo->getParameters().exhaustMuffling : 0.0);
    }

    Synthesizer::AudioParameters audio = synthesizer().getAudioParameters();
    audio.leveling = static_cast<float>(m_engine->getInitialLeveling());
    audio.blockVolume = static_cast<float>(m_engine->getInitialBlockVolume());
    audio.intakeVolume = static_cast<float>(m_engine->getInitialIntakeVolume());
    audio.pipeVolume = static_cast<float>(m_engine->getInitialPipeVolume());
    audio.mechanicalVolume = static_cast<float>(m_engine->getInitialMechanicalVolume());
    audio.timingVolume = static_cast<float>(m_engine->getInitialTimingVolume());
    synthesizer().setAudioParameters(audio);
}

void PistonEngineSimulator::initializePipes() {
    m_pipes.assign(static_cast<size_t>(m_engine->getExhaustSystemCount()), Pipes());
    m_pipeSamples.assign(m_pipes.size(), 0.0);
    for (size_t i = 0; i < m_pipes.size(); ++i) {
        const ExhaustSystem *exhaust = m_engine->getExhaustSystem(static_cast<int>(i));
        Pipes &pipes = m_pipes[i];

        // Longer systems than the longest, a volume's equivalent in some scripts, sound no different.
        constexpr double Shortest = units::distance(0.2, units::m), Longest = units::distance(5.0, units::m);
        ExhaustPipes::Parameters params;
        params.tailpipeLength = clamp(exhaust->getTailpipeLength(), Shortest, Longest);
        params.tailpipeArea = exhaust->getCollectorCrossSectionArea();
        for (int j = 0; j < m_engine->getCylinderCount(); ++j) {
            const Piston *piston = m_engine->getPiston(j);
            CylinderHead *head = m_engine->getHead(piston->getCylinderBank()->getIndex());
            if (head->getExhaustSystem(piston->getCylinderIndex()) != exhaust) continue;

            pipes.cylinders.push_back(j);
            pipes.gain = std::max(pipes.gain, exhaustGain(j));
            params.headerArea = head->getExhaustRunnerCrossSectionArea();
            params.headerLengths.push_back(clamp(
                exhaust->getPrimaryTubeLength() + head->getHeaderPrimaryLength(piston->getCylinderIndex()),
                Shortest, Longest));
        }
        pipes.portFlow.assign(pipes.cylinders.size(), 0.0);
        pipes.waves.initialize(
            params, static_cast<double>(getSimulationFrequency()), static_cast<uint32_t>(i + 1));
        params.portReflection = 1.0;
        pipes.tuning.initialize(
            params, static_cast<double>(getSimulationFrequency()), static_cast<uint32_t>(i + 1));
        pipes.meanPressure = m_engine->getExhaustSystem(static_cast<int>(i))->getSystem()->pressure();
    }
}

// Two impacts, each when it happens in the simulated engine:
//   - a valve meeting its seat, as hard as it still falls when it is almost shut;
//   - the piston's slap. The slanted rod presses it to one side of the cylinder while the gas pushes it down, to the
//     other once the rod has passed the axis. It crosses the clearance under a force that grows from zero at a
//     steady rate F', in the time t of clearance = F' t^3 / 6m, and lands at F' t^2 / 2m. A force smaller than the
//     piston's weight does not move it: in an engine at rest there is only the solver's jitter.
// However hard it is, an impact is not louder than Loudest.
void PistonEngineSimulator::addImpacts(int cylinder, EngineNoiseInput *noise) {
    constexpr double AlmostShut = units::distance(0.1, units::mm);
    constexpr double Clearance = units::distance(0.04, units::mm);
    constexpr double HardSeating = 1.0 * units::m / units::sec;
    constexpr double HardSlap = 0.25 * units::kg * units::m / units::sec;
    constexpr double Loudest = 2.0;
    constexpr double Gravity = 9.81 * units::m / (units::sec * units::sec);
    constexpr double Variation = 0.3;                       // from one impact to the next
    constexpr double ReferenceStep = 1.0E-4 * units::sec;   // an impact lasts one step: its area stays

    const double timestep = getTimestep();
    const int place = cylinder % EngineNoiseInput::Places;
    Piston *piston = m_engine->getPiston(cylinder);
    const CylinderBank *bank = piston->getCylinderBank();
    CylinderHead *head = m_engine->getHead(bank->getIndex());
    Impacts &last = m_impacts[static_cast<size_t>(cylinder)];
    const auto impact = [&](double strength) {
        return static_cast<float>(
            Loudest * std::tanh(strength / Loudest) * (1 + Variation * m_impactNoise.bipolar()) * ReferenceStep / timestep);
    };

    const auto valve = [&](double lift, double *lastLift) {
        if (*lastLift > AlmostShut && lift <= AlmostShut) {
            noise->valves[place] += impact((*lastLift - lift) / timestep / HardSeating);
        }
        *lastLift = lift;
    };
    valve(head->intakeValveLift(piston->getCylinderIndex()), &last.intakeLift);
    valve(head->exhaustValveLift(piston->getCylinderIndex()), &last.exhaustLift);

    ConnectingRod *rod = piston->getRod();
    double x0, y0, x1, y1;
    rod->m_body.localToWorld(0, rod->getBigEndLocal(), &x0, &y0);
    rod->m_body.localToWorld(0, rod->getLittleEndLocal(), &x1, &y1);
    const double slant = ((x1 - x0) * bank->getDy() - (y1 - y0) * bank->getDx()) / rod->getLength();
    const double gauge = m_engine->getChamber(cylinder)->m_system.pressure() - units::pressure(1.0, units::atm);
    const double sideForce = gauge * bank->boreSurfaceArea() * slant;
    if (std::abs(sideForce) > piston->getMass() * Gravity) {
        const int side = (sideForce > 0) ? 1 : -1;
        if (side == -last.side) {
            const double rate = std::abs(sideForce - last.sideForce) / timestep;
            const double time = std::cbrt(6 * piston->getMass() * Clearance / rate);
            noise->pistons[place] += impact(rate * time * time / 2 / HardSlap);
        }
        last.side = side;
    }
    last.sideForce = sideForce;
}

double PistonEngineSimulator::exhaustGain(int cylinder) const {
    const Piston *piston = m_engine->getPiston(cylinder);
    CylinderHead *head = m_engine->getHead(piston->getCylinderBank()->getIndex());
    const ExhaustSystem *exhaust = head->getExhaustSystem(piston->getCylinderIndex());
    const double length = head->getHeaderPrimaryLength(piston->getCylinderIndex()) + exhaust->getLength();
    return PressureToSample
        * head->getSoundAttenuation(piston->getCylinderIndex())
        * exhaust->getAudioVolume()
        / (m_engine->getCylinderCount() * length * length);
}

void PistonEngineSimulator::setPipeTuning(bool tuned) {
    for (int i = 0; i < m_engine->getCylinderCount(); ++i) m_engine->getChamber(i)->setPipeTuning(tuned);
    initializePipes();
}

// After the gas has moved for a step: the waves its flow made, and those that come back for the next.
void PistonEngineSimulator::updatePipeTuning() {
    constexpr double MeanPressureTime = 0.1 * units::sec;

    const double timestep = getTimestep();
    for (size_t i = 0; i < m_pipes.size(); ++i) {
        Pipes &pipes = m_pipes[i];
        if (pipes.cylinders.empty() || !m_engine->getChamber(pipes.cylinders[0])->getPipeTuning()) continue;

        const double pressure = m_engine->getExhaustSystem(static_cast<int>(i))->getSystem()->pressure();
        pipes.meanPressure += timestep / (MeanPressureTime + timestep) * (pressure - pipes.meanPressure);

        // ExhaustPipes is of waves about one atmosphere: they scale with the pressure they travel in.
        const double scale = pipes.meanPressure / units::pressure(1.0, units::atm);
        double temperature = 0;
        for (size_t j = 0; j < pipes.cylinders.size(); ++j) {
            CombustionChamber *chamber = m_engine->getChamber(pipes.cylinders[j]);
            pipes.portFlow[j] = chamber->takePipeFlow() / timestep;
            temperature += chamber->m_exhaustRunnerAndPrimary.temperature() / static_cast<double>(pipes.cylinders.size());
        }
        pipes.tuning.step(pipes.portFlow.data(), temperature);
        for (size_t j = 0; j < pipes.cylinders.size(); ++j) {
            CombustionChamber::PipeState state;
            state.wave = scale * pipes.tuning.returning(j);
            state.meanPressure = pipes.meanPressure;
            state.soundSpeed = pipes.tuning.soundSpeed();
            m_engine->getChamber(pipes.cylinders[j])->setPipeState(state);
        }
    }
}

double PistonEngineSimulator::getAverageOutputSignal() const {
    double sum = 0.0;
    for (int i = 0; i < m_engine->getExhaustSystemCount(); ++i) {
        sum += m_engine->getExhaustSystem(i)->getSystem()->pressure();
    }

    return sum / m_engine->getExhaustSystemCount();
}

// The exhaust pulses' delays (header primary + exhaust length at the speed of sound). The filters run once per
// simulation step, so they are sized at the simulation frequency; upstream used a fixed 10000, wrong for every
// other rate (and applied before the script's rate was set: Simulator::setSimulationFrequency re-runs this).
void PistonEngineSimulator::initializeDelayFilters() {
    const int cylinderCount = m_engine->getCylinderCount();
    for (int i = 0; i < cylinderCount; ++i) {
        Piston *piston = m_engine->getChamber(i)->getPiston();
        CylinderHead *head = m_engine->getChamber(i)->getCylinderHead();
        ExhaustSystem *exhaust = head->getExhaustSystem(piston->getCylinderIndex());
        const double exhaustLength =
            head->getHeaderPrimaryLength(piston->getCylinderIndex())
            + exhaust->getLength();
        const double speedOfSound = 343.0 * units::m / units::sec;
        const double delay = exhaustLength / speedOfSound;
        m_delayFilters[i].initialize(delay, static_cast<double>(getSimulationFrequency()));
    }
}

void PistonEngineSimulator::simulationFrequencyChanged() {
    if (!m_delayFilters.empty() && m_engine != nullptr) {
        initializeDelayFilters();
        initializePipes();
    }
}

void PistonEngineSimulator::placeAndInitialize() {
    const int cylinderCount = m_engine->getCylinderCount();
    for (int i = 0; i < cylinderCount; ++i) {
        ConnectingRod *rod = m_engine->getConnectingRod(i);

        if (rod->getRodJournalCount() != 0) {
            placeCylinder(i);
        }
    }

    for (int i = 0; i < cylinderCount; ++i) {
        placeCylinder(i);
    }

    for (int i = 0; i < cylinderCount; ++i) {
        m_engine->getChamber(i)->m_system.initialize(
            units::pressure(1.0, units::atm),
            m_engine->getChamber(i)->getVolume(),
            units::celcius(25.0)
        );
    }
    initializeDelayFilters();
    m_impacts.assign(static_cast<size_t>(cylinderCount), Impacts());

    m_engine->getIgnitionModule()->reset();

    m_exhaustSamples.assign(static_cast<size_t>(m_engine->getExhaustSystemCount()), 0.0);
    m_turboControls.assign(static_cast<size_t>(m_engine->getTurbochargerCount()), TurboControls());
}

void PistonEngineSimulator::placeCylinder(int i) {
    ConnectingRod *rod = m_engine->getConnectingRod(i);
    Piston *piston = m_engine->getPiston(i);
    CylinderBank *bank = piston->getCylinderBank();

    double p_x, p_y;
    if (rod->getMasterRod() != nullptr) {
        rod->getMasterRod()->getRodJournalPositionGlobal(rod->getJournal(), &p_x, &p_y);
    }
    else {
        rod->getCrankshaft()->getRodJournalPositionGlobal(rod->getJournal(), &p_x, &p_y);
    }

    // (bank->m_x + bank->m_dx * s - p_x)^2 + (bank->m_y + bank->m_dy * s - p_y)^2 = (rod->m_length)^2
    const double a = bank->getDx() * bank->getDx() + bank->getDy() * bank->getDy();
    const double b = -2 * bank->getDx() * (p_x - bank->getX()) - 2 * bank->getDy() * (p_y - bank->getY());
    const double c =
        (p_x - bank->getX()) * (p_x - bank->getX())
        + (p_y - bank->getY()) * (p_y - bank->getY())
        - rod->getLength() * rod->getLength();

    const double det = b * b - 4 * a * c;
    if (det < 0) return;

    const double sqrt_det = std::sqrt(det);
    const double s0 = (-b + sqrt_det) / (2 * a);
    const double s1 = (-b - sqrt_det) / (2 * a);

    const double s = std::max(s0, s1);
    if (s < 0) return;

    const double e_x = s * bank->getDx() + bank->getX();
    const double e_y = s * bank->getDy() + bank->getY();

    const double theta = ((e_y - p_y) > 0)
        ? std::acos((e_x - p_x) / rod->getLength())
        : 2 * constants::pi - std::acos((e_x - p_x) / rod->getLength());
    rod->m_body.theta = theta - constants::pi / 2;

    double cl_x, cl_y;
    rod->m_body.localToWorld(0, rod->getBigEndLocal(), &cl_x, &cl_y);
    rod->m_body.p_x += p_x - cl_x;
    rod->m_body.p_y += p_y - cl_y;

    piston->m_body.p_x = e_x;
    piston->m_body.p_y = e_y;
    piston->m_body.theta = bank->getAngle() + constants::pi;
}

void PistonEngineSimulator::simulateStep_() {
    const double timestep = getTimestep();
    IgnitionModule *im = m_engine->getIgnitionModule();
    im->update(timestep);

    const int cylinderCount = m_engine->getCylinderCount();
    InjectionPump *pump = m_engine->getInjectionPump();
    const bool compressionIgnition = pump != nullptr;
    // Engine::getThrottle is the plate's closure (1: shut); this is how far the pedal is down.
    const double pedal = 1.0 - m_engine->getThrottle();
    for (int i = 0; i < cylinderCount; ++i) {
        if (im->getIgnitionEvent(i)) {
            if (compressionIgnition) {
                m_engine->getChamber(i)->startInjection(
                    pump->getInjectionQuantity(pedal),
                    pump->getInjectionRate());
            }
            else {
                m_engine->getChamber(i)->ignite();
            }
        }

        m_engine->getChamber(i)->update(timestep);
    }

    for (int i = 0; i < cylinderCount; ++i) {
        m_engine->getChamber(i)->resetLastTimestepExhaustFlow();
        m_engine->getChamber(i)->resetLastTimestepIntakeFlow();
    }

    const int exhaustSystemCount = m_engine->getExhaustSystemCount();
    const int intakeCount = m_engine->getIntakeCount();
    const int fluidSteps = m_fluidSimulationSteps;
    const double fluidTimestep = timestep / fluidSteps;
    for (int i = 0; i < fluidSteps; ++i) {
        for (int j = 0; j < exhaustSystemCount; ++j) {
            m_engine->getExhaustSystem(j)->process(fluidTimestep);
        }

        for (int j = 0; j < intakeCount; ++j) {
            m_engine->getIntake(j)->process(fluidTimestep);
            m_engine->getIntake(j)->m_flowRate += m_engine->getIntake(j)->m_flow;
            m_airDrawn += m_engine->getIntake(j)->m_flow;
        }

        for (int j = 0; j < cylinderCount; ++j) {
            m_engine->getChamber(j)->flow(fluidTimestep);
        }
    }

    updatePipeTuning();

    // A diesel has no throttle: its turbo always sees an open intake (no blow-off; boost follows the exhaust).
    const double throttleOpening = compressionIgnition ? 1.0 : pedal;
    for (int i = 0; i < m_engine->getTurbochargerCount(); ++i) {
        m_engine->getTurbocharger(i)->process(timestep, throttleOpening);
    }

    im->resetIgnitionEvents();
}

double PistonEngineSimulator::getTotalExhaustFlow() const {
    double totalFlow = 0.0;
    for (int i = 0; i < m_engine->getCylinderCount(); ++i) {
        totalFlow += m_engine->getChamber(i)->getLastTimestepExhaustFlow();
    }

    return totalFlow;
}

void PistonEngineSimulator::endFrame() {
    Simulator::endFrame();

    if (m_engine == nullptr) {
        return;
    }

    const double frameTimestep = simulationSteps() * getTimestep();
    const int cylinderCount = m_engine->getCylinderCount();
    for (int i = 0; i < m_engine->getIntakeCount(); ++i) {
        m_engine->getIntake(i)->m_flowRate /= frameTimestep;
    }
}

void PistonEngineSimulator::destroy() {
    // The system first: it points into the constraints.
    if (m_system != nullptr) m_system->reset();

    m_crankConstraints.clear();
    m_crankshaftLinks.clear();
    m_crankshaftFrictionConstraints.clear();
    m_cylinderWallConstraints.clear();
    m_linkConstraints.clear();
    m_delayFilters.clear();
    m_exhaustSamples.clear();
    m_turboControls.clear();
    m_pipes.clear();
    m_pipeSamples.clear();
    m_impacts.clear();

    Simulator::destroy();  // the system itself, the synthesizer and the dyno samples
}

void PistonEngineSimulator::writeToSynthesizer() {
    const int exhaustSystemCount = m_engine->getExhaustSystemCount();
    std::fill(m_exhaustSamples.begin(), m_exhaustSamples.end(), 0.0);

    // The exhaust is silent with the crank still and at full level from this speed (rad/s) up.
    constexpr double FullSoundSpeed = 40.0;
    // The weight of the dynamic pressure of the flow along the pipe, in each direction, beside the static pressure.
    constexpr double DynamicPressureWeight = 0.1;

    const double attenuation = std::min(std::abs(filteredEngineSpeed()), FullSoundSpeed) / FullSoundSpeed;
    const double attenuation_3 = attenuation * attenuation * attenuation;

    const double timestep = getTimestep();
    const int cylinderCount = m_engine->getCylinderCount();
    for (int i = 0; i < cylinderCount; ++i) {
        Piston *piston = m_engine->getPiston(i);
        CylinderBank *bank = piston->getCylinderBank();
        CylinderHead *head = m_engine->getHead(bank->getIndex());
        ExhaustSystem *exhaust = head->getExhaustSystem(piston->getCylinderIndex());
        CombustionChamber *chamber = m_engine->getChamber(i);

        double exhaustFlow =
            attenuation_3 * (
                1.0 * (chamber->m_exhaustRunnerAndPrimary.pressure() - units::pressure(1.0, units::atm))
                + DynamicPressureWeight * chamber->m_exhaustRunnerAndPrimary.dynamicPressure(1.0, 0.0)
                + DynamicPressureWeight * chamber->m_exhaustRunnerAndPrimary.dynamicPressure(-1.0, 0.0));

        const double delayedExhaustPulse =
            m_delayFilters[i].fast_f(exhaustFlow);

        m_exhaustSamples[exhaust->getIndex()] +=
            exhaustGain(i) * delayedExhaustPulse;
    }

    for (int i = 0; i < m_engine->getTurbochargerCount(); ++i) {
        m_turboControls[static_cast<size_t>(i)] = m_engine->getTurbocharger(i)->getControls();
    }

    // The engine's own noise. With a turbocharger the mouth of the intake is the compressor's.
    double gasPressure[EngineNoiseInput::Places] = {};
    for (int i = 0; i < cylinderCount; ++i) {
        gasPressure[i % EngineNoiseInput::Places] += m_engine->getChamber(i)->m_system.pressure();
    }

    double airFlow = m_airDrawn / timestep;
    m_airDrawn = 0;
    double turboFlow = 0;
    bool boosted = false;
    for (int i = 0; i < m_engine->getTurbochargerCount(); ++i) {
        const Turbocharger *turbo = m_engine->getTurbocharger(i);
        if (turbo->boostsIntake()) {
            turboFlow += turbo->getAirFlow();
            boosted = true;
        }
    }
    if (boosted) airFlow = turboFlow;

    // At rest the flow through an open plate flips its sign from step to step (the pressures are equal but for the
    // solver's steps): smoothed away, below what the intake sounds at.
    constexpr double FlowSmoothing = 0.15E-3 * units::sec;
    const double smoothing = timestep / (FlowSmoothing + timestep);
    const double lastAirFlow = m_airFlow[1];
    m_airFlow[0] += smoothing * (airFlow - m_airFlow[0]);
    m_airFlow[1] += smoothing * (m_airFlow[0] - m_airFlow[1]);

    EngineNoiseInput noise;
    if (m_gasPressureKnown) {
        constexpr double BarPerMillisecond = units::bar / (1.0E-3 * units::sec);
        constexpr double PerMillisecond = 1.0 / (1.0E-3 * units::sec);
        for (int i = 0; i < EngineNoiseInput::Places; ++i) {
            noise.knock[i] =
                static_cast<float>((gasPressure[i] - m_lastGasPressure[i]) / timestep / BarPerMillisecond);
        }
        noise.induction = static_cast<float>((m_airFlow[1] - lastAirFlow) / timestep / PerMillisecond);
        noise.airFlow = static_cast<float>(m_airFlow[1]);
        for (int i = 0; i < cylinderCount; ++i) addImpacts(i, &noise);
        noise.speed = static_cast<float>(m_engine->getSpeed() / (2 * constants::pi));
    }
    std::copy(std::begin(gasPressure), std::end(gasPressure), m_lastGasPressure);
    m_gasPressureKnown = true;

    // The waves in the exhaust pipes, driven by what left the cylinders in this step.
    for (size_t i = 0; i < m_pipes.size(); ++i) {
        Pipes &pipes = m_pipes[i];
        double temperature = 0;
        for (size_t j = 0; j < pipes.cylinders.size(); ++j) {
            CombustionChamber *chamber = m_engine->getChamber(pipes.cylinders[j]);
            const double T = chamber->m_exhaustRunnerAndPrimary.temperature();
            pipes.portFlow[j] = chamber->getLastTimestepExhaustFlow() / timestep
                * constants::R * T / units::pressure(1.0, units::atm);
            temperature += T / static_cast<double>(pipes.cylinders.size());
        }
        m_pipeSamples[i] = attenuation_3 * pipes.gain * pipes.waves.step(pipes.portFlow.data(), temperature);
    }

    synthesizer().writeInput(m_exhaustSamples.data(), m_turboControls.data(), &noise, m_pipeSamples.data());
}

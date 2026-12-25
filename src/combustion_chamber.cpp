#include "../include/combustion_chamber.h"

#include "../include/constants.h"
#include "../include/units.h"
#include "../include/piston.h"
#include "../include/connecting_rod.h"
#include "../include/utilities.h"
#include "../include/exhaust_system.h"
#include "../include/cylinder_bank.h"
#include "../include/engine.h"

#include <cmath>

CombustionChamber::CombustionChamber() {
    m_crankcasePressure = 0.0;
    m_largestVolume = 0;
    m_piston = nullptr;
    m_head = nullptr;
    m_engine = nullptr;
    m_lit = false;
    m_litLastFrame = false;
    m_peakTemperature = 0;

    m_meanPistonSpeedToTurbulence = nullptr;
    m_nBurntFuel = 0;

    m_manifoldToRunnerFlowRate = 0;
    m_primaryToCollectorFlowRate = 0;
    m_pipeTuning = false;
    m_pipeFlow = 0;
    m_cylinderWidthApproximation = 0;
    m_cylinderCrossSectionSurfaceArea = 0;

    m_lastTimestepTotalExhaustFlow = 0;
    m_lastTimestepTotalIntakeFlow = 0;
    m_exhaustFlow = 0;
    m_exhaustFlowRate = 0;
    m_intakeFlowRate = 0;

    m_fuel = nullptr;
    m_lastInjectionMass = 0;
    m_totalInjectedMass = 0;
    m_lastEventAfr = 0;
    m_injecting = false;
}

CombustionChamber::~CombustionChamber() {
}

void CombustionChamber::initialize(const Parameters &params) {
    m_piston = params.Piston;
    m_head = params.Head;
    m_fuel = params.Fuel;
    m_crankcasePressure = params.CrankcasePressure;
    m_meanPistonSpeedToTurbulence = params.MeanPistonSpeedToTurbulence;

    m_pistonSpeed.assign(StateSamples, double());
    m_pressure.assign(StateSamples, double());
    for (int i = 0; i < StateSamples; ++i) {
        m_pistonSpeed[i] = 0;
        m_pressure[i] = 0;
    }

    Intake *intake = m_head->getIntake(m_piston->getCylinderIndex());
    ExhaustSystem *exhaust = m_head->getExhaustSystem(m_piston->getCylinderIndex());

    m_manifoldToRunnerFlowRate = intake->getRunnerFlowRate();
    m_primaryToCollectorFlowRate = exhaust->getPrimaryFlowRate();

    const double bore_r = m_head->getCylinderBank()->getBore() / 2.0;
    m_cylinderCrossSectionSurfaceArea = constants::pi * bore_r * bore_r;
    m_cylinderWidthApproximation = std::sqrt(m_cylinderCrossSectionSurfaceArea);

    const double height = getVolume() / m_cylinderCrossSectionSurfaceArea;
    m_system.setGeometry(
        m_cylinderWidthApproximation,
        height,
        1.0,
        0.0);

    const double intakeRunnerCrossSection = m_head->getIntakeRunnerCrossSectionArea();
    const double intakeRunnerWidth = std::sqrt(intakeRunnerCrossSection);
    const double manifoldRunnerLength = intake->getRunnerLength();
    const double manifoldRunnerVolume = intakeRunnerCrossSection * manifoldRunnerLength;
    const double totalIntakeRunnerVolume = m_head->getIntakeRunnerVolume() + manifoldRunnerVolume;
    const double overallIntakeRunnerLength = totalIntakeRunnerVolume / intakeRunnerCrossSection;
    m_intakeRunnerAndManifold.initialize(
        units::pressure(1.0, units::atm),
        totalIntakeRunnerVolume,
        units::celcius(25.0));
    m_intakeRunnerAndManifold.setGeometry(
        overallIntakeRunnerLength,
        intakeRunnerWidth,
        1.0,
        0.0);

    setPipeTuning(false);
}

void CombustionChamber::setPipeTuning(bool tuned) {
    m_pipeTuning = tuned;
    m_pipe = PipeState();
    m_pipeFlow = 0;

    // A port shorter than this would empty within a few steps.
    constexpr double ShortestPort = units::distance(5.0, units::cm);

    const ExhaustSystem *exhaust = m_head->getExhaustSystem(m_piston->getCylinderIndex());
    const double exhaustRunnerCrossSection = m_head->getExhaustRunnerCrossSectionArea();
    const double exhaustRunnerWidth = std::sqrt(exhaustRunnerCrossSection);
    const double exhaustTubeLength =
        exhaust->getPrimaryTubeLength() + m_head->getHeaderPrimaryLength(m_piston->getCylinderIndex());
    const double exhaustTubeVolume = exhaustRunnerCrossSection * exhaustTubeLength;
    const double totalExhaustRunnerVolume = tuned
        ? std::max(m_head->getExhaustRunnerVolume(), exhaustRunnerCrossSection * ShortestPort)
        : m_head->getExhaustRunnerVolume() + exhaustTubeVolume;
    const double overallExhaustRunnerLength = totalExhaustRunnerVolume / exhaustRunnerCrossSection;
    m_exhaustRunnerAndPrimary.initialize(
        units::pressure(1.0, units::atm),
        totalExhaustRunnerVolume,
        units::celcius(25.0));
    m_exhaustRunnerAndPrimary.setGeometry(
        overallExhaustRunnerLength,
        exhaustRunnerWidth,
        1.0,
        0.0);
}

// The port against a pipe: the pressure at the pipe's mouth is the returning wave's twice over (as at a wall) plus what
// the flow into it makes, by the pipe's impedance; so the port's own pressure sets the flow.
void CombustionChamber::flowIntoPipe(GasSystem *collector, double dt) {
    constexpr double FastestFlow = 0.6;  // Mach number

    GasSystem &port = m_exhaustRunnerAndPrimary;
    const double excess = port.pressure() - m_pipe.meanPressure - 2 * m_pipe.wave;
    const double mach = FastestFlow
        * std::tanh(excess / (port.heatCapacityRatio() * m_pipe.meanPressure) / FastestFlow);

    const GasSystem &source = (mach > 0) ? port : *collector;
    if (source.n() <= 0 || port.n() <= 0) return;

    // The gas at the port is hotter than what fills the pipe, and moves at its own speed; the wave it makes in the pipe
    // is that of the same Mach number.
    const double area = m_head->getExhaustRunnerCrossSectionArea();
    port.transfer(collector, mach * port.c() * area * dt * source.n() / source.volume());
    m_pipeFlow += mach * m_pipe.soundSpeed * area * dt;
}

void CombustionChamber::destroy() {
    m_pistonSpeed.clear();
    m_pressure.clear();
}

double CombustionChamber::getVolume() const {
    const double combustionPortVolume = m_head->getCombustionChamberVolume();
    const CylinderBank *bank = m_head->getCylinderBank();

    const double area = bank->boreSurfaceArea();
    const double s =
        m_piston->relativeX() * bank->getDx()
        + m_piston->relativeY() * bank->getDy();
    const double sweep =
        area * (bank->getDeckHeight() - s - m_piston->getCompressionHeight());

    return sweep + combustionPortVolume - m_piston->getDisplacement();
}

double CombustionChamber::pistonSpeed() const {
    const CylinderBank *bank = m_head->getCylinderBank();
    return
        m_piston->m_body.v_x * bank->getDx()
        + m_piston->m_body.v_y * bank->getDy();
}

double CombustionChamber::calculateMeanPistonSpeed() const {
    double avg = 0;
    for (int i = 0; i < StateSamples; ++i) {
        avg += m_pistonSpeed[i];
    }

    avg /= StateSamples;
    return avg;
}

double CombustionChamber::calculateFiringPressure() const {
    double firingPressure = 0;
    for (int i = 0; i < StateSamples; ++i) {
        if (m_pressure[i] > firingPressure) {
            firingPressure = m_pressure[i];
        }
    }

    return firingPressure;
}

bool CombustionChamber::popLitLastFrame() {
    const bool lit = m_litLastFrame;
    m_litLastFrame = false;

    return lit;
}

void CombustionChamber::ignite() {
    if (!m_lit) {
        if (m_system.mix().p_fuel == 0) return;

        const double afr = m_system.mix().p_o2 / m_system.mix().p_fuel;
        const double equivalenceRatio = afr / m_fuel->getMolecularAfr();
        // A spark lights the charge only between these (oxygen to fuel, relative to stoichiometric).
        constexpr double LeanLimit = 1.9, RichLimit = 0.5;
        if (equivalenceRatio < RichLimit) return;
        else if (equivalenceRatio > LeanLimit) return;

        // Nor does it light a charge that is too thin: a flame dies out in little mixture among much burnt gas. In
        // between it is a matter of chance. A misfired charge leaves unburnt, or helps the next one light.
        // The faster the engine, the more its turbulence tears at a weak flame.
        constexpr double SureChargeAtIdle = 0.075, LargestSureCharge = 0.20;
        constexpr double SureChargePerSpeed = 0.016 / (units::m / units::sec), SureChargeAtRest = 0.03;
        constexpr double HopelessShare = 0.6;
        const double sureCharge = clamp(
            SureChargeAtRest + SureChargePerSpeed * calculateMeanPistonSpeed(), SureChargeAtIdle, LargestSureCharge);
        const double hopelessCharge = HopelessShare * sureCharge;
        if (m_random.uniform() > (freshCharge() - hopelessCharge) / (sureCharge - hopelessCharge)) return;

        // Dilution is measured against a reference charge with this much oxygen per unit of inert gas (upstream's
        // figure; fresh air has 0.27).
        constexpr double ReferenceOxygenPerInert = 0.7;
        const double idealInert = m_system.mix().p_o2 / ReferenceOxygenPerInert;
        const double dilution = (m_system.mix().p_inert / idealInert) - 1;

        m_flameEvent.lastVolume = getVolume();
        m_flameEvent.travel_x = 0;
        m_flameEvent.travel_y = 0;
        m_flameEvent.lit_n = 0;
        m_flameEvent.total_n = m_system.n();
        m_flameEvent.percentageLit = 0;
        m_flameEvent.globalMix = m_system.mix();
        m_lit = true;
        m_litLastFrame = true;

        const double randomness =
            m_fuel->getBurningEfficiencyRandomness();
        const double lowEfficiencyAttenuation =
            m_fuel->getLowEfficiencyAttenuation();
        const double maxBurningEfficiency =
            m_fuel->getMaxBurningEfficiency();
        const double maxTurbulenceEffect =
            m_fuel->getMaxTurbulenceEffect();
        const double maxDilutionEffect =
            m_fuel->getMaxDilutionEffect();

        const double turbulence =
            m_meanPistonSpeedToTurbulence->sampleTriangle(
                calculateMeanPistonSpeed());
        const double mixingFactor =
            1.0 - (
                clamp(turbulence / maxTurbulenceEffect)
                * clamp(1 - dilution / maxDilutionEffect));
        const double rand_s =
            lowEfficiencyAttenuation
            * ((1 - randomness) + randomness * m_random.uniform());
        const double efficiencyAttenuation =
            (mixingFactor * rand_s + (1 - mixingFactor));
        m_flameEvent.efficiency =
            efficiencyAttenuation * maxBurningEfficiency;
        m_flameEvent.flameSpeed = m_fuel->flameSpeed(
            turbulence,
            afr,
            m_system.temperature(),
            m_system.pressure(),
            calculateFiringPressure(),
            units::pressure(160, units::psi));
    }
}

// The mixture's oxygen as a share of what the cylinder holds filled with fresh air (1 atm, 25 C).
double CombustionChamber::freshCharge() const {
    constexpr double OxygenInAir = 0.25;  // the intake's air
    const double n_full =
        units::pressure(1.0, units::atm) * m_largestVolume / (constants::R * units::celcius(25.0));
    return m_system.n_o2() / (OxygenInAir * n_full);
}

void CombustionChamber::updateAfterburn(double dt) {
    // The header follows the gas in it, to well below its temperature (it is cooled from outside), in seconds.
    constexpr double Ambient = units::celcius(25.0);
    constexpr double WallShare = 0.4;
    constexpr double WallTime = 4.0;
    GasSystem &gas = m_exhaustRunnerAndPrimary;
    const double target = Ambient + WallShare * (gas.temperature() - Ambient);
    m_afterburn.wallTemperature += dt / (WallTime + dt) * (target - m_afterburn.wallTemperature);

    if (!m_afterburn.active) {
        // Below this share of oxygen (of 0.25 in the air of the intake) nothing burns: not what a fired cylinder leaves.
        constexpr double LeastOxygen = 0.10;
        const GasSystem::Mix mix = gas.mix();
        if (mix.p_o2 < LeastOxygen || mix.p_fuel <= 0) return;

        // The chance that it lights, per second in a fresh charge: rising steeply with the temperature.
        constexpr double RateConstant = 1.6E5, ActivationTemperature = 9000;
        constexpr double FreshFuel = 0.02;
        const double afterburn =
            m_head->getExhaustSystem(m_piston->getCylinderIndex())->getAfterburn();
        const double temperature = std::fmax(m_afterburn.wallTemperature, std::fmin(gas.temperature(), 1000.0));
        const double rate = afterburn * RateConstant * std::exp(-ActivationTemperature / temperature)
            * clamp(mix.p_fuel / FreshFuel);
        if (m_random.uniform() >= rate * dt) return;

        // Pockets of all sizes, mostly small.
        constexpr double SmallestPocket = 0.05, LargestPocket = 0.6;
        const double size = m_random.uniform();
        m_afterburn.active = true;
        m_afterburn.time = 0;
        m_afterburn.fuel_n =
            (SmallestPocket + (LargestPocket - SmallestPocket) * size * size) * gas.n_fuel();
    }

    constexpr double BurnTime = 0.5E-3;
    const double t0 = m_afterburn.time / BurnTime, t1 = (m_afterburn.time + dt) / BurnTime;
    const double burnt = m_afterburn.fuel_n * (1 - std::exp(t0 * t0 - t1 * t1));
    burnFuel(&gas, burnt);
    m_afterburn.fuel_n -= burnt;
    m_afterburn.time += dt;
    if (t1 > 3.0) m_afterburn.active = false;
}

void CombustionChamber::update(double dt) {
    m_system.setVolume(getVolume());
    m_largestVolume = std::fmax(m_largestVolume, m_system.volume());
    if (!m_injecting) updateAfterburn(dt);

    updateCycleStates();

    m_intakeFlowRate = m_head->intakeFlowRate(m_piston->getCylinderIndex());
    m_exhaustFlowRate = m_head->exhaustFlowRate(m_piston->getCylinderIndex());
}

void CombustionChamber::flow(double dt) {
    if (m_system.temperature() > m_peakTemperature) {
        m_peakTemperature = m_system.temperature();
    }

    const double volume = getVolume();
    const double cylinderHeight = volume / m_cylinderCrossSectionSurfaceArea;
    const double cylinderSurfaceArea =
        cylinderHeight * constants::pi * m_head->getCylinderBank()->getBore()
        + m_cylinderCrossSectionSurfaceArea * 2;

    // Heat to the cylinder's walls, which the coolant holds at this temperature; W/(m^2 K).
    constexpr double WallTemperature = units::celcius(90.0);
    constexpr double WallHeatTransfer = 100;
    constexpr double CrankcaseTemperature = units::celcius(25.0);
    const double dT = WallTemperature - m_system.temperature();

    m_system.changeEnergy(dT * cylinderSurfaceArea * WallHeatTransfer * dt);
    m_system.flow(m_piston->getBlowbyK(), dt, m_crankcasePressure, CrankcaseTemperature);

    Intake *intake = m_head->getIntake(m_piston->getCylinderIndex());
    ExhaustSystem *exhaust = m_head->getExhaustSystem(m_piston->getCylinderIndex());

    const double start_n = m_system.n();

    GasSystem::FlowParameters flowParams;
    flowParams.dt = dt;

    flowParams.k_flow = m_manifoldToRunnerFlowRate;
    flowParams.crossSectionArea_0 = intake->getPlenumCrossSectionArea();
    flowParams.crossSectionArea_1 = m_head->getIntakeRunnerCrossSectionArea();
    flowParams.direction_x = 1.0;
    flowParams.direction_y = 0.0;
    flowParams.system_0 = &intake->m_system;
    flowParams.system_1 = &m_intakeRunnerAndManifold;
    GasSystem::flow(flowParams);

    m_intakeRunnerAndManifold.dissipateExcessVelocity();

    flowParams.k_flow = m_intakeFlowRate;
    flowParams.crossSectionArea_0 = m_head->getIntakeRunnerCrossSectionArea();
    flowParams.crossSectionArea_1 = volume / cylinderHeight;
    flowParams.direction_x = 1.0;
    flowParams.direction_y = 0.0;
    flowParams.system_0 = &m_intakeRunnerAndManifold;
    flowParams.system_1 = &m_system;
    const double intakeFlow = GasSystem::flow(flowParams);

    m_intakeRunnerAndManifold.dissipateExcessVelocity();
    m_system.dissipateExcessVelocity();

    flowParams.k_flow = m_exhaustFlowRate;
    flowParams.crossSectionArea_0 = volume / cylinderHeight;
    flowParams.crossSectionArea_1 = m_head->getExhaustRunnerCrossSectionArea();
    flowParams.direction_x = 1.0;
    flowParams.direction_y = 0.0;
    flowParams.system_0 = &m_system;
    flowParams.system_1 = &m_exhaustRunnerAndPrimary;
    const double exhaustFlow = GasSystem::flow(flowParams);

    m_system.dissipateExcessVelocity();
    m_exhaustRunnerAndPrimary.dissipateExcessVelocity();

    if (m_pipeTuning) {
        flowIntoPipe(exhaust->getSystem(), dt);
    }
    else {
        flowParams.k_flow = m_primaryToCollectorFlowRate;
        flowParams.crossSectionArea_0 = m_head->getExhaustRunnerCrossSectionArea();
        flowParams.crossSectionArea_1 = exhaust->getCollectorCrossSectionArea();
        flowParams.direction_x = 1.0;
        flowParams.direction_y = 0.0;
        flowParams.system_0 = &m_exhaustRunnerAndPrimary;
        flowParams.system_1 = exhaust->getSystem();
        GasSystem::flow(flowParams);
    }

    m_intakeRunnerAndManifold.updateVelocity(dt, intake->getVelocityDecay());
    m_system.updateVelocity(dt, 0.5);
    if (m_pipeTuning) {
        // The gas's inertia is the waves'.
        constexpr double PortVelocityDecay = 0.1E-3 * units::sec;
        m_exhaustRunnerAndPrimary.dissipateVelocity(dt, PortVelocityDecay);
    }
    else {
        m_exhaustRunnerAndPrimary.updateVelocity(dt, exhaust->getVelocityDecay());
    }

    if (std::abs(intakeFlow) > 1E-9 && m_lit) {
        m_lit = false;
    }

    if (std::abs(intakeFlow) > 1E-9 && m_dieselEvent.active) {
        m_dieselEvent.active = false;
    }

    if (m_dieselEvent.active) {
        updateDieselEvent(dt);
    }

    m_exhaustFlow = exhaustFlow;
    m_lastTimestepTotalExhaustFlow += exhaustFlow;
    m_lastTimestepTotalIntakeFlow += intakeFlow;

    if (m_lit && !m_dieselEvent.active) {
        CylinderBank *bank = m_head->getCylinderBank();
        const double totalTravel_x = bank->getBore() / 2;
        const double totalTravel_y = volume / bank->boreSurfaceArea();
        const double expansion = volume / m_flameEvent.lastVolume;
        const double lastTravel_x = m_flameEvent.travel_x;
        const double lastTravel_y = m_flameEvent.travel_y * expansion;
        const double flameSpeed = m_flameEvent.flameSpeed;

        m_flameEvent.travel_x =
            std::fmin(lastTravel_x + dt * flameSpeed, totalTravel_x);
        m_flameEvent.travel_y =
            std::fmin(lastTravel_y + dt * flameSpeed, totalTravel_y);

        if (lastTravel_x < m_flameEvent.travel_x || lastTravel_y < m_flameEvent.travel_y) {
            const double burnedVolume =
                m_flameEvent.travel_x * m_flameEvent.travel_x
                * constants::pi * m_flameEvent.travel_y;
            const double prevBurnedVolume =
                lastTravel_x * lastTravel_x * constants::pi * lastTravel_y;
            const double litVolume = burnedVolume - prevBurnedVolume;
            const double n = (litVolume / volume) * m_system.n();

            const double fuelBurned =
                m_system.react(n * m_flameEvent.efficiency, m_flameEvent.globalMix);
            const double massFuelBurned = fuelBurned * m_fuel->getMolecularMass();
            m_system.changeEnergy(
                massFuelBurned * m_fuel->getEnergyDensity());

            m_flameEvent.lit_n += n;
            m_flameEvent.percentageLit += litVolume / volume;

            m_nBurntFuel += massFuelBurned;
        }
        else {
            m_lit = false;
        }

        m_flameEvent.lastVolume = volume;
    }
}

void CombustionChamber::startInjection(double fuelMass, double injectionRate) {
    m_lastInjectionMass = fuelMass;
    m_injecting = true;

    m_dieselEvent = DieselEvent();
    if (fuelMass <= 0 || injectionRate <= 0) {
        m_lastEventAfr = 0;
        return;
    }

    m_dieselEvent.active = true;

    // No two cycles are alike.
    constexpr double DelayVariation = 0.1;
    constexpr double PremixedVariation = 0.25;
    m_dieselEvent.ignitionThreshold = 1.0 + DelayVariation * m_random.bipolar();
    m_dieselEvent.premixedShare = 1.0 + PremixedVariation * m_random.bipolar();
    m_dieselEvent.injectionRemaining = fuelMass;
    m_dieselEvent.injectionRate = injectionRate;
    m_dieselEvent.trapped_o2_n = m_system.n_o2();
}

double CombustionChamber::burnFuel(double n_fuel) {
    const double fuelBurned = burnFuel(&m_system, n_fuel);
    m_nBurntFuel += fuelBurned * m_fuel->getMolecularMass();
    m_dieselEvent.burned_n += fuelBurned;

    return fuelBurned;
}

double CombustionChamber::burnFuel(GasSystem *system, double n_fuel) {
    if (n_fuel <= 0) return 0;

    // A stoichiometric parcel: react() takes whatever of it the cylinder still holds.
    const double o2PerFuel = m_fuel->getO2PerFuel();
    GasSystem::Mix parcel;
    parcel.p_fuel = 1 / (1 + o2PerFuel);
    parcel.p_o2 = o2PerFuel / (1 + o2PerFuel);
    parcel.p_inert = 0;

    const double fuelBurned = system->react(
        n_fuel * (1 + o2PerFuel),
        parcel,
        o2PerFuel,
        m_fuel->getProductsPerReactants());
    const double massFuelBurned = fuelBurned * m_fuel->getMolecularMass();
    system->changeEnergy(
        massFuelBurned * m_fuel->getEnergyDensity() * m_fuel->getMaxBurningEfficiency());

    return fuelBurned;
}

void CombustionChamber::updateDieselEvent(double dt) {
    DieselEvent &e = m_dieselEvent;

    // Injection: liquid fuel at about injector temperature, taking its latent heat from the charge as it evaporates.
    if (e.injectionRemaining > 0) {
        constexpr double InjectedFuelTemperature = units::celcius(60.0);
        const double dm = std::fmin(e.injectionRemaining, e.injectionRate * dt);
        const double dn = dm / m_fuel->getMolecularMass();
        GasSystem::Mix fuel;
        fuel.p_fuel = 1.0;
        fuel.p_inert = 0.0;
        fuel.p_o2 = 0.0;
        m_system.gainN(
            dn,
            GasSystem::kineticEnergyPerMol(InjectedFuelTemperature, m_system.degreesOfFreedom()),
            fuel);
        m_system.changeEnergy(-dm * m_fuel->getLatentHeat());

        e.injectionRemaining -= dm;
        m_totalInjectedMass += dm;
        e.injected_n += dn;
    }

    if (!e.ignited) {
        if (e.injected_n > 0) {
            e.delayIntegral += dt / m_fuel->ignitionDelay(m_system.temperature(), m_system.pressure());
        }

        if (e.delayIntegral >= e.ignitionThreshold) {
            // Auto-ignition: what mixed during the delay goes up in a moment.
            e.ignited = true;
            // The richer it is, the less of it has mixed well enough (the shape of Watson's correlation).
            constexpr double RichnessExponent = 0.37;
            const double richness = clamp(
                m_system.n_fuel() * m_fuel->getO2PerFuel() / std::fmax(e.trapped_o2_n, 1E-12));
            const double mixed = 1.0 - std::pow(richness, RichnessExponent);
            e.premixed_n = std::fmin(
                m_fuel->getPremixedBurnFraction() * mixed * e.premixedShare, 1.0) * m_system.n_fuel();
            m_lit = true;
            m_litLastFrame = true;
        }
    }

    if (e.ignited) {
        // The least turbulence the diffusion burn mixes with, and the share of the injected fuel left unburnt at
        // which the event is over.
        constexpr double MinimumTurbulence = 0.2;
        constexpr double BurntOutFraction = 1E-3;

        const double n_fuel = m_system.n_fuel();
        // The flame spreads from where it lit: burnt by the time t is 1 - exp(-(t / T)^2), so the pressure's rise
        // starts smoothly.
        const double t0 = e.burnTime / m_fuel->getPremixedBurnTime();
        const double t1 = (e.burnTime + dt) / m_fuel->getPremixedBurnTime();
        e.burnTime += dt;
        const double premixed = std::fmin(e.premixed_n, n_fuel) * (1 - std::exp(t0 * t0 - t1 * t1));
        e.premixed_n = std::fmax(e.premixed_n - premixed, 0.0);

        const double turbulence = std::fmax(
            m_meanPistonSpeedToTurbulence->sampleTriangle(calculateMeanPistonSpeed()),
            MinimumTurbulence);
        const double mixingRate = m_fuel->getDiffusionBurnRate() * turbulence;
        const double unmixed = std::fmax(n_fuel - premixed - e.premixed_n, 0.0);
        const double diffusion = unmixed * (1 - std::exp(-mixingRate * dt));

        burnFuel(premixed + diffusion);

        if (e.injectionRemaining <= 0 && m_system.n_fuel() < BurntOutFraction * e.injected_n) {
            e.active = false;
            m_lit = false;
        }
    }

    if (e.injected_n > 0) {
        // Air/fuel by mass, counting the fresh air the trapped oxygen stands for.
        constexpr double OxygenMassFractionOfAir = 0.232;
        m_lastEventAfr =
            (molar_mass::oxygen * e.trapped_o2_n / OxygenMassFractionOfAir)
            / (e.injected_n * m_fuel->getMolecularMass());
    }
}

double CombustionChamber::lastEventAfr() const {
    if (m_injecting) return m_lastEventAfr;

    const double totalFuel = m_flameEvent.globalMix.p_fuel * m_flameEvent.total_n;
    const double totalOxygen = m_flameEvent.globalMix.p_o2 * m_flameEvent.total_n;
    const double totalInert = m_flameEvent.globalMix.p_inert * m_flameEvent.total_n;


    if (totalFuel == 0) return 0;
    else {
        return
            (molar_mass::oxygen * totalOxygen + totalInert * molar_mass::nitrogen)
            / (totalFuel * molar_mass::octane);
    }
}

double CombustionChamber::calculateFrictionForce(double v_s) const {
    const double cylinderWallForce = m_piston->calculateCylinderWallForce();

    const double F_coul = m_frictionModel.frictionCoeff * cylinderWallForce;
    const double v_st = m_frictionModel.breakawayFrictionVelocity * constants::root_2;
    const double v_coul = m_frictionModel.breakawayFrictionVelocity / 10;
    const double F_brk = m_frictionModel.breakawayFriction;
    const double v = std::abs(v_s);

    const double F_0 = constants::root_2 * constants::e * (F_brk - F_coul);
    const double F_1 = v / v_st;
    const double F_2 = std::exp(-F_1 * F_1) * F_1;
    const double F_3 = F_coul * std::tanh(v / v_coul);
    const double F_4 = m_frictionModel.viscousFrictionCoefficient * v;

    return F_0 * F_2 + F_3 + F_4;
}

void CombustionChamber::updateCycleStates() {
    double crankAngle = m_engine->getOutputCrankshaft()->getCycleAngle();
    if (std::isnan(crankAngle) || std::isinf(crankAngle)) {
        crankAngle = 0.0;
    }

    const int i = (int)std::round((crankAngle / (4 * constants::pi)) * (StateSamples - 1.0));

    m_pistonSpeed[i] = std::abs(pistonSpeed());
    m_pressure[i] = m_system.pressure();
}

void CombustionChamber::apply(atg_scs::SystemState *system) {
    CylinderBank *bank = m_head->getCylinderBank();
    const double area = (bank->getBore() * bank->getBore() / 4.0) * constants::pi;
    const double v_x = system->v_x[m_piston->m_body.index];
    const double v_y = system->v_y[m_piston->m_body.index];

    const double v_s =
        v_x * bank->getDx() + v_y * bank->getDy();

    const double pressureDifferential = m_system.pressure() - m_crankcasePressure;
    const double force = -area * pressureDifferential;

    if (std::isnan(force) || std::isinf(force)) {
        assert(false);
    }

    constexpr double limit = 1E-3;
    const double abs_v_s = std::fmin(std::abs(v_s), limit);
    const double attenuation = abs_v_s / limit;

    const double F = calculateFrictionForce(v_s) * attenuation;
    const double F_fric = (v_s > 0)
        ? -F
        : F;

    system->applyForce(
        0.0,
        0.0,
        (force + F_fric) * bank->getDx(),
        (force + F_fric) * bank->getDy(),
        m_piston->m_body.index);
}

double CombustionChamber::getFrictionForce() const {
    CylinderBank *bank = m_head->getCylinderBank();
    const double v_x = m_piston->m_body.v_x;
    const double v_y = m_piston->m_body.v_y;

    const double v_s =
        v_x * bank->getDx() + v_y * bank->getDy();

    return calculateFrictionForce(v_s);
}
